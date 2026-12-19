/*
 * Wallpaper-loop compatibility for cached MP4 files.
 *
 * ColorOS 7.1's MP4 extractor returns END_OF_STREAM when seeking back to the
 * start of some MP4s that carry a presentation timecode (tmcd) track, which
 * leaves the Star Video Wallpaper loop stuck on its final frame. The video
 * payload and timing are valid; removing the unused tmcd track plus its tref
 * makes the same device loop it correctly.
 *
 * When the wallpaper engine opens its cached MP4 for reading, turn the tmcd
 * trak and any tref that names it into same-sized "free" boxes in place.
 * Nothing is re-encoded and no media offset changes. Other files and the
 * original GIF/video selected by the user are never touched.
 */
#include <linux/dcache.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/namei.h>
#include <linux/ratelimit.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/vmalloc.h>
#include "sdcardfs.h"

#define MP4_MAX_MOOV_SIZE	(8U * 1024U * 1024U)
#define MP4_MAX_BOX_SIZE	(4U * 1024U * 1024U)
#define MP4_MAX_PATCHES		8

struct mp4_box {
	u32 off;
	u32 size;
	u32 hdr;
	u8 type[4];
};

struct mp4_patch {
	u64 off;
	u32 size;
	u32 hdr;
};

static u32 mp4_u32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) |
	       ((u32)p[2] << 8) | (u32)p[3];
}

static u64 mp4_u64(const u8 *p)
{
	return ((u64)mp4_u32(p) << 32) | mp4_u32(p + 4);
}

static int mp4_box_at(const u8 *buf, u32 end, u32 pos, struct mp4_box *box)
{
	u64 size;
	u32 raw, hdr;

	if (pos > end || end - pos < 8)
		return -EINVAL;
	raw = mp4_u32(buf + pos);
	if (raw == 1) {
		if (end - pos < 16)
			return -EINVAL;
		size = mp4_u64(buf + pos + 8);
		hdr = 16;
	} else if (!raw) {
		size = end - pos;
		hdr = 8;
	} else {
		size = raw;
		hdr = 8;
	}
	if (size < hdr || size > (u64)(end - pos))
		return -EINVAL;
	box->off = pos;
	box->size = (u32)size;
	box->hdr = hdr;
	memcpy(box->type, buf + pos + 4, 4);
	return 0;
}

static bool mp4_handler_is_tmcd(const u8 *buf, const struct mp4_box *hdlr)
{
	if (hdlr->size - hdlr->hdr < 12)
		return false;
	/* FullBox version/flags, pre_defined, then the handler type. */
	return !memcmp(buf + hdlr->off + hdlr->hdr + 8, "tmcd", 4);
}

static bool mp4_mdia_is_tmcd(const u8 *buf, const struct mp4_box *mdia)
{
	u32 end = mdia->off + mdia->size;
	u32 pos = mdia->off + mdia->hdr;
	struct mp4_box hdlr;

	while (pos < end) {
		if (mp4_box_at(buf, end, pos, &hdlr))
			return false;
		if (!memcmp(hdlr.type, "hdlr", 4))
			return mp4_handler_is_tmcd(buf, &hdlr);
		pos = hdlr.off + hdlr.size;
	}
	return false;
}

static bool mp4_trak_is_tmcd(const u8 *buf, const struct mp4_box *trak)
{
	u32 end = trak->off + trak->size;
	u32 pos = trak->off + trak->hdr;
	struct mp4_box mdia;

	while (pos < end) {
		if (mp4_box_at(buf, end, pos, &mdia))
			return false;
		if (!memcmp(mdia.type, "mdia", 4))
			return mp4_mdia_is_tmcd(buf, &mdia);
		pos = mdia.off + mdia.size;
	}
	return false;
}

static bool mp4_tref_has_tmcd(const u8 *buf, u32 end,
			      const struct mp4_box *tref)
{
	u32 pos = tref->off + tref->hdr;
	u32 tref_end = tref->off + tref->size;
	struct mp4_box ref;

	if (tref->size < tref->hdr || tref_end > end)
		return false;
	while (pos < tref_end) {
		if (mp4_box_at(buf, tref_end, pos, &ref))
			return false;
		if (!memcmp(ref.type, "tmcd", 4))
			return true;
		pos = ref.off + ref.size;
	}
	return false;
}

static void mp4_add_patch(struct mp4_patch *patches, int *count,
			  u64 moov_off, const struct mp4_box *box)
{
	if (*count >= MP4_MAX_PATCHES)
		return;
	patches[*count].off = moov_off + box->off;
	patches[*count].size = box->size;
	patches[*count].hdr = box->hdr;
	(*count)++;
}

static int mp4_scan_moov(const u8 *buf, u32 len, u32 moov_hdr, u64 moov_off,
			 struct mp4_patch *patches)
{
	struct mp4_box box;
	u32 pos = moov_hdr;
	int count = 0;

	while (pos < len && count < MP4_MAX_PATCHES) {
		if (mp4_box_at(buf, len, pos, &box))
			break;
		if (!memcmp(box.type, "trak", 4)) {
			if (mp4_trak_is_tmcd(buf, &box)) {
				mp4_add_patch(patches, &count, moov_off, &box);
			} else {
				u32 trak_end = box.off + box.size;
				u32 cpos = box.off + box.hdr;
				struct mp4_box child;

				while (cpos < trak_end &&
				       count < MP4_MAX_PATCHES) {
					if (mp4_box_at(buf, trak_end, cpos,
						       &child))
						break;
					if (!memcmp(child.type, "tref", 4) &&
					    mp4_tref_has_tmcd(buf, trak_end,
							      &child))
						mp4_add_patch(patches, &count,
							      moov_off, &child);
					cpos = child.off + child.size;
				}
			}
		} else if (!memcmp(box.type, "tref", 4) &&
			   mp4_tref_has_tmcd(buf, len, &box)) {
			mp4_add_patch(patches, &count, moov_off, &box);
		}
		pos = box.off + box.size;
	}
	return count;
}

static int mp4_read_full(struct file *file, void *buf, u32 len, u64 off)
{
	u32 done = 0;

	while (done < len) {
		loff_t pos = (loff_t)(off + done);
		ssize_t got = kernel_read(file, (u8 *)buf + done,
					  len - done, &pos);

		if (got <= 0)
			return got < 0 ? (int)got : -EIO;
		done += (u32)got;
	}
	return 0;
}

static int mp4_apply_patches(struct file *lower_file, const u8 *moov,
			     u64 moov_off, const struct mp4_patch *patches,
			     int count)
{
	struct file *write_file;
	int i, done = 0;

	/* kernel_write needs a writable file; the caller's lower file is RO. */
	write_file = dentry_open(&lower_file->f_path, O_WRONLY,
				 current_cred());
	if (IS_ERR(write_file)) {
		pr_warn_ratelimited("sdcardfs: MP4 compat could not open cache for write: %ld\n",
				    PTR_ERR(write_file));
		return 0;
	}
	for (i = 0; i < count; i++) {
		u8 *zero;
		loff_t pos;
		ssize_t replaced;

		if (patches[i].size > MP4_MAX_BOX_SIZE)
			break;
		zero = vzalloc(patches[i].size);
		if (!zero)
			break;
		/* Preserve the original size/header, relabel the box as free. */
		memcpy(zero, moov + (patches[i].off - moov_off),
		       patches[i].hdr);
		memcpy(zero + 4, "free", 4);
		pos = (loff_t)patches[i].off;
		replaced = kernel_write(write_file, zero, patches[i].size,
					&pos);
		vfree(zero);
		if (replaced != patches[i].size) {
			pr_warn_ratelimited("sdcardfs: MP4 compat short write: %zd/%u\n",
					    replaced, patches[i].size);
			break;
		}
		done++;
	}
	fput(write_file);
	return done;
}

static int mp4_compat_file(struct file *lower_file)
{
	u64 file_size = i_size_read(file_inode(lower_file));
	u64 off = 0;
	struct mp4_patch patches[MP4_MAX_PATCHES];

	while (off + 8 <= file_size) {
		u8 hdr[16];
		loff_t pos = (loff_t)off;
		size_t want = file_size - off < sizeof(hdr) ?
			      (size_t)(file_size - off) : sizeof(hdr);
		ssize_t got;
		u64 size;
		u32 hdr_len;

		got = kernel_read(lower_file, hdr, want, &pos);
		if (got < 8)
			break;
		size = mp4_u32(hdr);
		hdr_len = 8;
		if (size == 1) {
			if (got < 16)
				break;
			size = mp4_u64(hdr + 8);
			hdr_len = 16;
		} else if (!size) {
			size = file_size - off;
		}
		if (size < hdr_len || size > file_size - off)
			break;
		if (!memcmp(hdr + 4, "moov", 4)) {
			u8 *moov;
			int count;

			if (size > MP4_MAX_MOOV_SIZE)
				break;
			moov = vmalloc((size_t)size);
			if (!moov)
				return 0;
			if (!mp4_read_full(lower_file, moov, (u32)size, off)) {
				count = mp4_scan_moov(moov, (u32)size, hdr_len,
						      off, patches);
				if (count)
					count = mp4_apply_patches(lower_file,
								  moov, off,
								  patches,
								  count);
			} else {
				count = 0;
			}
			vfree(moov);
			return count;
		}
		off += size;
	}
	return 0;
}

static bool mp4_qstr_is(const struct qstr *name, const char *text)
{
	size_t len = strlen(text);

	return name->len == len && !memcmp(name->name, text, len);
}

static bool mp4_is_wallpaper_cache(struct dentry *dentry)
{
	struct dentry *parent;
	const char *name = dentry->d_name.name;
	u32 len = dentry->d_name.len;
	bool under_vcache = false, under_cache = false;
	int depth = 0;

	if (len < 5 || name[len - 4] != '.' ||
	    (name[len - 3] != 'm' && name[len - 3] != 'M') ||
	    (name[len - 2] != 'p' && name[len - 2] != 'P') ||
	    name[len - 1] != '4')
		return false;
	parent = dget_parent(dentry);
	while (parent && depth++ < 16) {
		if (!under_vcache) {
			if (mp4_qstr_is(&parent->d_name, "vcache"))
				under_vcache = true;
		} else if (!under_cache) {
			if (mp4_qstr_is(&parent->d_name, "cache"))
				under_cache = true;
		} else if (mp4_qstr_is(&parent->d_name, "yyc.xk.core")) {
			dput(parent);
			return true;
		}
		if (IS_ROOT(parent))
			break;
		{
			struct dentry *next = dget_parent(parent);
			dput(parent);
			parent = next;
		}
	}
	if (parent)
		dput(parent);
	return false;
}

/*
 * Only the Star Video Wallpaper engine's own video cache is considered:
 * /storage/emulated/0/Android/data/yyc.xk.core/cache/vcache/ MP4 files.
 * Called from sdcardfs_open() after the lower file is open, with the
 * sdcardfs credential override still active. A failure here must never
 * prevent the file from opening.
 */
void sdcardfs_mp4_compat(struct file *file, struct file *lower_file,
			 struct dentry *dentry)
{
	static DEFINE_MUTEX(mp4_compat_lock);
	int changed;

	if (!lower_file || (file->f_flags & O_ACCMODE) != O_RDONLY)
		return;
	if (!mp4_is_wallpaper_cache(dentry))
		return;
	mutex_lock(&mp4_compat_lock);
	changed = mp4_compat_file(lower_file);
	mutex_unlock(&mp4_compat_lock);
	if (changed > 0)
		pr_info("sdcardfs: removed %d MP4 timecode reference(s) for wallpaper loop\n",
			changed);
}
