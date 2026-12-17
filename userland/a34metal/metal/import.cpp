/*
 * A texture over an IOSurface (-newTextureWithDescriptor:iosurface:plane:), by the first road that serves it:
 *   in place       the surface's own memory under the library's texture (the plug-in's drawable import);
 *   two planes     YCbCr 4:2:0 read and never drawn into: copied into an RGBA8 texture of the library's;
 *   copy in        read and never drawn into, one plane of 80, 81, 70, 30 or 10: copied into one of its own;
 *   copy back      BGRA8 drawn into: the library's own texture, copied into the surface after each command
 *                  buffer that draws into it (the Mali's road: no RedwoodGPU service to lay one over).
 * Each kind of surface asked for is said once in the kernel's kept lines, and whether it came: a widget is
 * another process's surface, and one that did not come is a layer drawn with nothing (24 October).
 */
#include "rwm.h"

#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace {

void
say(const char *line)
{
	rwm_keep(line);
}

/* the first, second, fourth, eighth... time a site says it (as the plug-in's RW_AGAIN) */
bool
again(unsigned long &times)
{
	return (++times & (times - 1)) == 0;
}

void
tell_kind(IOSurfaceRef s, unsigned plane, const struct rwa_texture_shape &shape, bool placed, const char *why)
{
	static struct { unsigned format, fourcc, plane, usage; } seen[24];
	static unsigned seen_count;
	static int told;
	const unsigned fourcc = (unsigned)IOSurfaceGetPixelFormat(s);
	unsigned i;

	for (i = 0; i < seen_count; i++) {
		if (seen[i].format == shape.pixel_format && seen[i].fourcc == fourcc && seen[i].plane == plane &&
		    seen[i].usage == shape.usage) {
			break;
		}
	}
	/* each whole-screen surface a texture is made over, by its number (the snapshots of the closing
	 * animation read black: which of them this process draws) */
	if (told < 30 && IOSurfaceGetWidthOfPlane(s, plane) == 750 && IOSurfaceGetHeightOfPlane(s, plane) == 1624) {
		char line[120];

		told++;
		snprintf(line, sizeof(line), "!rwm surface %u: a texture over it in %s, usage %#x, %s", IOSurfaceGetID(s),
			 getprogname(), shape.usage, placed ? "in place" : "NOT in place");
		say(line);
	}
	if (i == seen_count && seen_count < 24) {
		char line[240];

		seen[seen_count].format = shape.pixel_format;
		seen[seen_count].fourcc = fourcc;
		seen[seen_count].plane = plane;
		seen[seen_count].usage = shape.usage;
		seen_count++;
		snprintf(line, sizeof(line), "!rwm surface texture: format %u, surface '%c%c%c%c' %zux%zu plane %u, "
			 "usage %#x, type %u: %s", shape.pixel_format, fourcc >> 24 & 0xff, fourcc >> 16 & 0xff,
			 fourcc >> 8 & 0xff, fourcc & 0xff, IOSurfaceGetWidthOfPlane(s, plane),
			 IOSurfaceGetHeightOfPlane(s, plane), plane, shape.usage, shape.type, placed ? "in place" : why);
		say(line);
	}
}

/*
 * (a34icons) The byte order a 'BGRA' surface arrived in, said once per surface, so the next boot names the
 * icon surfaces and their order instead of leaving the road to inference. The opaque texel whose byte 0 and
 * byte 2 are most apart is where a pixel's two ends show: a surface the CPU filled (the icon road decodes
 * into kCVPixelFormatType_32BGRA) keeps blue in byte 0, one this GPU drew keeps red there, which is the end
 * its sampler reads red from. A surface with no CPU base address is one the kernel holds for the GPU, and
 * says so. This is the measurement the exchange in rwm_surface_import rests on.
 */
void
say_bgra(IOSurfaceRef s, unsigned usage, unsigned format)
{
	static uint32_t seen[64];
	static unsigned n;
	const uint32_t id = IOSurfaceGetID(s);

	for (unsigned i = 0; i < n; i++) {
		if (seen[i] == id) {
			return;
		}
	}
	if (n == sizeof(seen) / sizeof(seen[0])) {
		return;
	}
	seen[n++] = id;

	const size_t width = IOSurfaceGetWidthOfPlane(s, 0), height = IOSurfaceGetHeightOfPlane(s, 0);
	const size_t row = IOSurfaceGetBytesPerRowOfPlane(s, 0);
	const uint8_t *base = (const uint8_t *)IOSurfaceGetBaseAddressOfPlane(s, 0);
	int best = -1;
	size_t bx = 0, by = 0;

	if (base != nullptr) {
		for (size_t y = 0; y < height; y++) {
			for (size_t x = 0; x < width; x++) {
				const uint8_t *t = base + y * row + x * 4;

				if (t[3] == 0) {
					continue;
				}
				int d = (int) t[0] - (int) t[2];

				if (d < 0) {
					d = -d;
				}
				if (best < 0 || d > best) {
					best = d;
					bx = x;
					by = y;
				}
			}
		}
	}
	if (base != nullptr && best >= 0) {
		const uint8_t *t = base + by * row + bx * 4;

		rwm_print("a34bgra: surface %u %zux%zu usage %#x format %u, texel (%zu,%zu) ends most apart "
			  "%02x %02x %02x %02x, byte0 %s byte2\n", id, width, height, usage, format, bx, by, t[0], t[1],
			  t[2], t[3], t[0] > t[2] ? ">" : t[0] < t[2] ? "<" : "=");
	} else {
		rwm_print("a34bgra: surface %u %zux%zu usage %#x format %u, %s\n", id, width, height, usage, format,
			  base == nullptr ? "no CPU base address" : "no opaque texel");
	}
}

} // namespace

/*
 * The formats CoreAnimation's Metal renderer picks for a display it believes is extended-range (the iPhone
 * X's): Apple's private 5xx values beside BGRA10_XR (552), which no public SDK names and the compiler
 * library refuses as unknown. This panel is 8-bit BGRA, so they are made BGRA8Unorm (80), and said once.
 */
extern "C" unsigned
rwm_known_format(unsigned format)
{
	static uint8_t told[8];

	if (format >= 550 && format <= 555) {
		/*
		 * (metal-fx) Boot-arg rwm_xr: "bgrx" (the default) keeps 554/555 (BGR10_XR, no alpha), which the
		 * compiler library makes B8G8R8X8 -- the alpha reads 1, as on Apple's GPU; a BGRA8 target kept
		 * whatever alpha was written (a clear's 0: transparent or black where CoreAnimation means
		 * opaque). "f16" makes 550-553 RGBA16Float (the extended range kept, twice the memory) and
		 * 554/555 B8G8R8X8. "bgra": every one BGRA8Unorm, as before.
		 */
		static int mode = -1;

		if (mode < 0) {
			mode = rwm_boot_arg("rwm_xr=bgra") ? 0 : rwm_boot_arg("rwm_xr=f16") ? 2 : 1;
		}
		unsigned made = mode == 0 ? 80 : format >= 554 ? format : mode == 2 ? 115 : 80;

		if (!told[format - 550]) {
			told[format - 550] = 1;
			rwm_print("pixel format %u is taken as %s (%u): an extended-range format of Apple's own, for an "
				  "8-bit panel (rwm_xr=bgra: all BGRA8, as before)\n", format,
				  made == 80 ? "BGRA8Unorm" : made == 115 ? "RGBA16Float" : "B8G8R8X8, alpha 1", made);
		}
		return made;
	}
	return format;
}

/* (metal-fx) The same for a texture over an IOSurface: an XR surface is laid in place as BGRA8, as before (its
 * memory is four bytes a pixel whatever the name says) */
extern "C" unsigned
rwm_surface_format(unsigned format)
{
	return format >= 550 && format <= 555 ? 80 : rwm_known_format(format);
}

extern "C" struct rwm_texture *
rwm_surface_import(struct rwa_device *device, IOSurfaceRef s, unsigned plane, const struct rwa_texture_shape *asked,
		   rwm_in_place_fn in_place, void *context, struct rwm_import *road, char *why, size_t why_size,
		   bool framebuffer_only)
{
	const struct rwm_air *air = rwm_air();
	struct rwa_texture_shape shape = *asked;
	struct rwa_texture *texture;

	memset(road, 0, sizeof(*road));
	if (device == nullptr) {
		rwm_print("a drawable's texture needs the compiler library\n");
		return nullptr;
	}
	/*
	 * (a34icons) A 'BGRA' surface the CPU can address is one the CPU filled: the icon road decodes into
	 * kCVPixelFormatType_32BGRA, which keeps blue in byte 0, while this GPU draws B8G8R8A8 into an R8G8B8A8
	 * internal format and samples red out of byte 0 (pan_format.c's blendable table; a clear of red leaves
	 * 0xFF in byte 0). Laid in place it is sampled with the two ends exchanged and the App Store icon comes
	 * out orange. The copy-in road reads a surface's CPU address and exchanges the ends before the sampler
	 * reads them, so such a surface is refused in place and takes it.
	 *
	 * What the measurement says those surfaces are (a34bgra, a34road): full-screen snapshots SpringBoard fills
	 * and the window server samples in place -- so the copy-in writes the exchanged order back into the surface
	 * itself, not only into this process's texture, or what is on screen never changes. What must not take that
	 * road is what the GPU draws into and the OVL scans out: the display's scan-out pool, and the full-screen
	 * surfaces backboardd samples mid-transition (framebufferOnly false, RenderTarget set). Copying an 11 MB
	 * screen-sized surface in for each of those samples is what made an app open stutter, so anything carrying
	 * MTLTextureUsageRenderTarget stays in place whatever framebufferOnly says; only a surface read and never
	 * drawn into (usage 0x6 clear) is exchanged.
	 */
	if (plane == 0 && IOSurfaceGetPixelFormat(s) == 0x42475241) {
		say_bgra(s, shape.usage, shape.pixel_format);
	}
	const bool bgra_surface = (shape.pixel_format == 80 || shape.pixel_format == 81) &&
	    IOSurfaceGetPixelFormat(s) == 0x42475241;
	const bool exchange_bgra = plane == 0 && bgra_surface && IOSurfaceGetBaseAddressOfPlane(s, 0) != nullptr &&
	    !(shape.usage & 0x6);

	if (bgra_surface && plane == 0) {
		static unsigned road_said;

		if (road_said < 40) {
			road_said++;
			rwm_print("a34road: surface %u usage %#x fbOnly %d: %s\n", IOSurfaceGetID(s), shape.usage,
				  framebuffer_only, exchange_bgra ? "exchanged, copy-in road" : "in place");
		}
	}
	if (exchange_bgra) {
		snprintf(why, why_size,
			 "a 'BGRA' surface the CPU filled and reads but never draws into: refused in place so it "
			 "takes the copy-in road, which exchanges its ends and writes them back into the surface for "
			 "the window server's in-place sample (a34icons)");
		texture = nullptr;
	} else {
		texture = in_place(context, device, s, plane, &shape, road, why, why_size);
	}
	tell_kind(s, plane, shape, texture != nullptr, why);
	/* (metal-fx) rwm_scene: every surface of 600 pixels or wider a texture is made over, the first 80: its number,
	 * size, format and usage, and whether it is laid in place (else the reason, and the roads below) */
	if (rwm_scene_on() && IOSurfaceGetWidthOfPlane(s, plane) >= 600) {
		static unsigned scene_said;

		if (scene_said++ < 80) {
			const uint32_t fourcc = IOSurfaceGetPixelFormat(s);

			rwm_print("scene: import surface %u '%c%c%c%c' %zux%zu plane %u, format %u, usage %#x: %s\n",
				  IOSurfaceGetID(s), (char)(fourcc >> 24), (char)(fourcc >> 16), (char)(fourcc >> 8),
				  (char)fourcc, IOSurfaceGetWidthOfPlane(s, plane), IOSurfaceGetHeightOfPlane(s, plane), plane,
				  shape.pixel_format, shape.usage, texture != nullptr ? "in place" : why);
		}
	}
	if (texture == nullptr && shape.pixel_format == 500) {
		static int said500;

		if (said500++ < 4) {
			char line[200];

			snprintf(line, sizeof(line), "!rwm ycbcr surface: plane %u, %zu planes, usage %#x, %zux%zu", plane,
				 IOSurfaceGetPlaneCount(s), shape.usage, IOSurfaceGetWidth(s), IOSurfaceGetHeight(s));
			say(line);
		}
	}
	/* YCbCr in two planes, read and never drawn into: packed into one RGBA8 texture */
	if (texture == nullptr && plane == 0 && shape.pixel_format == 500 && !(shape.usage & 0x4) &&
	    IOSurfaceGetPlaneCount(s) == 2 && air->texture_create != nullptr && air->texture_write != nullptr) {
		char why2[256] = { 0 };
		struct rwa_texture_shape rgba = shape;
		struct rwa_texture *own;

		rgba.pixel_format = 70;         /* MTLPixelFormatRGBA8Unorm */
		own = air->texture_create(device, &rgba, why2, sizeof(why2));
		if (own != nullptr) {
			struct rwm_texture *copy = rwm_texture_new(own, &rgba);

			if (copy != nullptr) {
				rwm_texture_copy_in_from(copy, s, true);
				road->kind = RWM_IMPORT_COPY_IN;
			}
			return copy;
		}

		static unsigned long times;

		if (again(times)) {
			rwm_print("no texture to pack a YCbCr surface into: %s\n", why2);
		}

		char line[240];

		snprintf(line, sizeof(line), "!rwm ycbcr: no RGBA8 texture: %s", why2);
		say(line);
	}
	/* read and never drawn into (no MTLTextureUsageRenderTarget, 0x4), or a CPU-filled 'BGRA' surface
	 * exchanged on this road (a34icons): copied in */
	if (texture == nullptr && plane == 0 && (exchange_bgra || !(shape.usage & 0x4)) &&
	    IOSurfaceGetPlaneCount(s) <= 1 &&
	    (shape.pixel_format == 80 || shape.pixel_format == 81 || shape.pixel_format == 70 ||
	     shape.pixel_format == 30 || shape.pixel_format == 10) && air->texture_create != nullptr &&
	    air->texture_write != nullptr) {
		char why2[256] = { 0 };
		struct rwa_texture *own = air->texture_create(device, &shape, why2, sizeof(why2));

		if (own != nullptr) {
			struct rwm_texture *copy = rwm_texture_new(own, &shape);

			if (copy != nullptr) {
				rwm_texture_copy_in_from(copy, s, false);
				road->kind = RWM_IMPORT_COPY_IN;

				/* (metal-fx) which surfaces take this road ('LA08' as RG8, 'A008' as R8): said */
				static unsigned said;
				const uint32_t fourcc = IOSurfaceGetPixelFormat(s);

				if (said++ < 12) {
					rwm_print("surface '%c%c%c%c' %zux%zu (%zu bytes a row) is copied into a texture of "
						  "format %u before the command buffers that read it\n",
						  (char)(fourcc >> 24), (char)(fourcc >> 16), (char)(fourcc >> 8),
						  (char)fourcc, IOSurfaceGetWidth(s), IOSurfaceGetHeight(s),
						  IOSurfaceGetBytesPerRow(s), shape.pixel_format);
				}
			}
			return copy;
		}

		static unsigned long times;

		if (again(times)) {
			rwm_print("no texture to copy a surface into: %s\n", why2);
		}
	}
	if (texture == nullptr && plane == 0 && shape.pixel_format == 80 && air->texture_create != nullptr &&
	    air->texture_read != nullptr) {
		char why2[256] = { 0 };

		texture = air->texture_create(device, &shape, why2, sizeof(why2));
		if (texture != nullptr) {
			struct rwm_texture *copy = rwm_texture_new(texture, &shape);
			static int told;

			if (!told) {
				char line[200];

				told = 1;
				rwm_print("a surface's texture is Mesa's own, copied into the surface after each command "
					  "buffer that draws into it (%s)\n", why);
				snprintf(line, sizeof(line), "!rwm surfaces copied back: %s", why);
				say(line);
			}
			if (copy != nullptr) {
				rwm_texture_copy_back_to(copy, s);
				road->kind = RWM_IMPORT_COPY_BACK;
			}
			return copy;
		}
		rwm_print("no drawable and no texture to copy back from: %s\n", why2);
	}
	if (texture == nullptr) {
		static unsigned long times;

		if (again(times)) {
			rwm_print("no drawable: %s\n", why);
		}
		return nullptr;
	}

	static int imported;

	if (!imported) {
		char line[200];

		imported = 1;
		snprintf(line, sizeof(line), "!rwm surfaces drawn in place: surface %u, %ux%u, %u bytes a row",
			 road->surface, road->width, road->height, road->row_bytes);
		say(line);
	}
	road->kind = RWM_IMPORT_IN_PLACE;

	struct rwm_texture *made = rwm_texture_new(texture, &shape);

	if (made != nullptr) {
		rwm_texture_set_in_place(made, road->surface);
	}
	return made;
}
