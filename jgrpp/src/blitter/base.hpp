/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file base.hpp Base for all blitters. */

#ifndef BLITTER_BASE_HPP
#define BLITTER_BASE_HPP

#include "../spritecache.h"
#include "../spriteloader/spriteloader.hpp"
#include "../core/math_func.hpp"

#include <array>
#include <utility>

struct NightGrade;

/** The modes of blitting we can do. */
enum class BlitterMode : uint8_t {
	Normal,                     ///< Perform the simple blitting.
	ColourRemap,                ///< Perform a colour remapping.
	Transparent,                ///< Perform transparency darkening remapping.
	TransparentRemap,           ///< Perform transparency colour remapping.
	CrashRemap,                 ///< Perform a crash remapping.
	BlackRemap,                 ///< Perform remapping to a completely blackened sprite
	NormalWithBrightness,       ///< Perform a simple blitting with brightness adjustment
	ColourRemapWithBrightness,  ///< Perform a colour remapping with brightness adjustment
	Ghost,                      ///< Draw a vehicle in a tunnel faint over the scene, with its colours remapped (ghost_pixel.hpp)
};

/** Helper for using specialised functions designed to prevent whenever it's possible things like:
 *  - IO (reading video buffer),
 *  - calculations (alpha blending),
 *  - heavy branching (remap lookups and animation buffer handling).
 */
enum BlitterSpriteFlags : uint8_t {
	BSF_NONE        = 0,
	BSF_TRANSLUCENT = 1 << 1, ///< The sprite has at least 1 translucent pixel.
	BSF_NO_REMAP    = 1 << 2, ///< The sprite has no remappable colour pixel.
	BSF_NO_ANIM     = 1 << 3, ///< The sprite has no palette animated pixel.
};
DECLARE_ENUM_AS_BIT_SET(BlitterSpriteFlags);

/** Depth shading across one water tile, drawn by a blitter whose DrawsWaterShade() holds (docs/water-depth-code.md Look). */
struct WaterShadeParams {
	std::array<uint32_t, 4> depth;  ///< Depths in decimetres at the tile's N, E, S and W corners.
	const uint8_t *brightness;      ///< Brightness by depth in quarter decimetres, #WATER_SHADE_LEVELS entries.
	int u;                          ///< Tile position of the first drawn pixel's centre toward the W corner, in 1/4096 of a tile.
	int v;                          ///< The same toward the E corner.
	int u_dx, v_dx, u_dy, v_dy;     ///< Their steps per pixel right and per row down.
	bool all_pixels;                ///< Set for a sprite of water alone, so every pixel is lit, not only the animated water colours.
	uint uniform;                   ///< The one brightness when all corners agree, else 0.
};

/**
 * How all blitters should look like. Extend this class to make your own.
 */
class Blitter : public SpriteEncoder {
	uint8_t screen_depth = 0;

protected:
	void SetScreenDepth(uint8_t depth)
	{
		this->screen_depth = depth;
		this->SetIs32BppSupported(depth > 8);
	}

public:
	/** Parameters related to blitting. */
	struct BlitterParams {
		const void *sprite; ///< Pointer to the sprite how ever the encoder stored it
		const uint8_t *remap;  ///< XXX -- Temporary storage for remap array
		int brightness_adjust; ///< Brightness adjustment

		int skip_left;      ///< How much pixels of the source to skip on the left (based on zoom of dst)
		int skip_top;       ///< How much pixels of the source to skip on the top (based on zoom of dst)
		int width;          ///< The width in pixels that needs to be drawn to dst
		int height;         ///< The height in pixels that needs to be drawn to dst
		int sprite_width;   ///< Real width of the sprite
		int sprite_height;  ///< Real height of the sprite
		int left;           ///< The left offset in the 'dst' in pixels to start drawing
		int top;            ///< The top offset in the 'dst' in pixels to start drawing

		void *dst;          ///< Destination buffer
		int pitch;          ///< The pitch of the destination buffer

		const NightGrade *night_grade; ///< For #BlitterMode::Ghost, the grade the scene was drawn under, or nullptr by day
		GhostRule ghost_rule; ///< For #BlitterMode::Ghost, whose ghost is drawn
		uint ghost_parity;  ///< For #BlitterMode::Ghost in 8bpp, which draws every other pixel: the checker's phase at the destination's top left pixel
		const WaterShadeParams *water_shade; ///< For #BlitterMode::Normal, the depth shading of a water ground sprite, or nullptr
		bool over_water_only; ///< For #BlitterMode::Normal, draw only over the animated water the anim buffer holds. A blitter without one draws nothing
	};

	/** Types of palette animation. */
	enum class PaletteAnimation : uint8_t {
		None, ///< No palette animation
		VideoBackend, ///< Palette animation should be done by video backend (8bpp only!)
		Blitter, ///< The blitter takes care of the palette animation
	};

	/**
	 * Get the screen depth this blitter works for.
	 *  This is either: 8, 16, 24 or 32.
	 * @return Screen depth in bits per pixel.
	 */
	inline uint8_t GetScreenDepth() const
	{
		return this->screen_depth;
	}

	/**
	 * Draw an image to the screen, given an amount of params defined above.
	 * @param bp Parameters for the blitting of the image.
	 * @param mode The blitting mode to perform.
	 * @param zoom The zoom level to draw at.
	 */
	virtual void Draw(Blitter::BlitterParams *bp, BlitterMode mode, ZoomLevel zoom) = 0;

	/** Whether Draw takes #BlitterMode::Ghost. Others draw ghosts as a plain transparency remap. */
	virtual bool DrawsGhosts() const { return false; }

	/** Whether Draw lights water pixels by #BlitterParams::water_shade. Others get the tile's mean brightness, or nothing. */
	virtual bool DrawsWaterShade() const { return false; }

	/**
	 * Draw a colourtable to the screen. This is: the colour of the screen is read
	 *  and is looked-up in the palette to match a new colour, which then is put
	 *  on the screen again.
	 * @param dst the destination pointer (video-buffer).
	 * @param width the width of the buffer.
	 * @param height the height of the buffer.
	 * @param pal the palette to use.
	 */
	virtual void DrawColourMappingRect(void *dst, int width, int height, PaletteID pal) = 0;

	/**
	 * Grade a drawn rectangle of the screen for night (DESIGN.md Day and night). Blitters without it leave the map in daylight.
	 * @param dst the destination pointer (video-buffer).
	 * @param width the width of the rectangle.
	 * @param height the height of the rectangle.
	 * @param grade the night grade to apply.
	 */
	virtual void NightGradeRect([[maybe_unused]] void *dst, [[maybe_unused]] int width, [[maybe_unused]] int height, [[maybe_unused]] const NightGrade &grade) {}

	/**
	 * What a screen pixel holds, colour and animation, so the night windows can tell which pixels a sprite drew and whether a later one covered them.
	 * @param video the pixel's pointer (video-buffer).
	 * @return a value that differs when the pixel shows something else.
	 */
	virtual uint64_t NightPixelKey([[maybe_unused]] const void *video) { return 0; }

	/**
	 * Mark a screen pixel so any later draw over it changes its #NightPixelKey, even one that draws the same colour, or clear the mark.
	 * @param video the pixel's pointer (video-buffer).
	 * @param mark whether to set the mark or clear it.
	 */
	virtual void NightMarkPixel([[maybe_unused]] void *video, [[maybe_unused]] bool mark) {}

	/**
	 * Save the colours a rectangle of the screen shows before the night grade, for a pool of light to bring back.
	 * @param src the source pointer (video-buffer).
	 * @param width the width of the rectangle.
	 * @param height the height of the rectangle.
	 * @param saved receives the colours row by row, alpha 0 where palette animation will draw over a light.
	 */
	virtual void NightSavePixels([[maybe_unused]] const void *src, [[maybe_unused]] int width, [[maybe_unused]] int height, [[maybe_unused]] Colour *saved) {}

	/**
	 * Light a graded rectangle of the screen back toward the colours saved before the grade.
	 * @param dst the destination pointer (video-buffer).
	 * @param width the width of the rectangle.
	 * @param height the height of the rectangle.
	 * @param saved the colours #NightSavePixels saved, row by row.
	 * @param weight per pixel, the share in 255ths of each saved channel to bring back, and in alpha the share of the graded colour to replace.
	 * @param weight_pitch the distance between the rows of @p weight.
	 */
	virtual void NightRelight([[maybe_unused]] void *dst, [[maybe_unused]] int width, [[maybe_unused]] int height, [[maybe_unused]] const Colour *saved, [[maybe_unused]] const Colour *weight, [[maybe_unused]] int weight_pitch) {}

	/**
	 * Blend a colour over a rectangle of the screen, over the colour each palette pixel shows, which then stops animating.
	 * @param dst the destination pointer (video-buffer).
	 * @param width the width of the rectangle.
	 * @param height the height of the rectangle.
	 * @param colour the colour to blend in.
	 * @param alpha how far in 255ths the colour covers the screen.
	 */
	virtual void BlendRect([[maybe_unused]] void *dst, [[maybe_unused]] int width, [[maybe_unused]] int height, [[maybe_unused]] Colour colour, [[maybe_unused]] uint8_t alpha) {}

	/**
	 * Draw a lit window over a graded rectangle of the screen.
	 * @param dst the destination pointer (video-buffer).
	 * @param width the width of the rectangle.
	 * @param height the height of the rectangle.
	 * @param colour the window's light.
	 * @param alpha how far in 255ths the light covers the wall.
	 */
	virtual void NightWindow(void *dst, int width, int height, Colour colour, uint8_t alpha) { this->BlendRect(dst, width, height, colour, alpha); }

	/**
	 * Move the destination pointer the requested amount x and y, keeping in mind
	 *  any pitch and bpp of the renderer.
	 * @param video The destination pointer (video-buffer) to scroll.
	 * @param x How much you want to scroll to the right.
	 * @param y How much you want to scroll to the bottom.
	 * @return A new destination pointer moved the the requested place.
	 */
	virtual void *MoveTo(void *video, int x, int y) = 0;

	/**
	 * Draw a pixel with a given colour on the video-buffer.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param colour A pixel colour.
	 */
	virtual void SetPixel(void *video, int x, int y, PixelColour colour) = 0;

	/**
	 * Draw a pixel with a given 32bpp colour on the video-buffer.
	 * Fall back to an 8bpp colour if 32bpp colour is not available.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param colour A 8bpp mapping colour.
	 * @param colour32 A 32bpp colour.
	 */
	virtual void SetPixel32(void *video, int x, int y, PixelColour colour, uint32_t colour32) = 0;

	/**
	 * Draw a rectangle of pixels on the video-buffer.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param colours A 8bpp colour mapping buffer.
	 * @param lines The number of lines.
	 * @param width The length of the lines.
	 * @param pitch The pitch of the colours buffer
	 */
	virtual void SetRect(void *video, int x, int y, const uint8_t *colours, uint lines, uint width, uint pitch) = 0;

	/**
	 * Draw a rectangle of pixels on the video-buffer (no LookupColourInPalette).
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param colours A 32bpp colour buffer.
	 * @param lines The number of lines.
	 * @param width The length of the lines.
	 * @param pitch The pitch of the colours buffer.
	 */
	virtual void SetRect32(void *video, int x, int y, const uint32_t *colours, uint lines, uint width, uint pitch) { NOT_REACHED(); };

	/**
	 * Draw a rectangle of pixels on the video-buffer, skipping any pixels with the value 0xD7.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param colours A 8bpp colour mapping buffer.
	 * @param lines The number of lines.
	 * @param width The length of the lines.
	 * @param pitch The pitch of the colours buffer
	 */
	virtual void SetRectNoD7(void *video, int x, int y, const uint8_t *colours, uint lines, uint width, uint pitch) = 0;

	/**
	 * Make a single horizontal line in a single colour on the video-buffer.
	 * @param video The destination pointer (video-buffer).
	 * @param width The length of the line.
	 * @param height The height of the line.
	 * @param colour A pixel colour.
	 */
	virtual void DrawRect(void *video, int width, int height, PixelColour colour) = 0;

	/**
	 * Make a single horizontal line in a single colour on the video-buffer.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x position within video-buffer.
	 * @param y The y position within video-buffer.
	 * @param width The length of the line.
	 * @param height The height of the line.
	 * @param colour A 8bpp mapping colour.
	 */
	virtual void DrawRectAt(void *video, int x, int y, int width, int height, PixelColour colour) = 0;

	/**
	 * Draw a line with a given colour.
	 * @param video The destination pointer (video-buffer).
	 * @param x The x coordinate from where the line starts.
	 * @param y The y coordinate from where the line starts.
	 * @param x2 The x coordinate to where the line goes.
	 * @param y2 The y coordinate to where the lines goes.
	 * @param screen_width The width of the screen you are drawing in (to avoid buffer-overflows).
	 * @param screen_height The height of the screen you are drawing in (to avoid buffer-overflows).
	 * @param colour A pixel colour.
	 * @param width Line width.
	 * @param dash Length of dashes for dashed lines. 0 means solid line.
	 */
	virtual void DrawLine(void *video, int x, int y, int x2, int y2, int screen_width, int screen_height, PixelColour colour, int width, int dash = 0) = 0;

	/**
	 * Copy from a buffer to the screen.
	 * @param video The destination pointer (video-buffer).
	 * @param src The buffer from which the data will be read.
	 * @param width The width of the buffer.
	 * @param height The height of the buffer.
	 * @note You can not do anything with the content of the buffer, as the blitter can store non-pixel data in it too!
	 */
	virtual void CopyFromBuffer(void *video, const void *src, int width, int height) = 0;

	/**
	 * Copy from the screen to a buffer.
	 * @param video The destination pointer (video-buffer).
	 * @param dst The buffer in which the data will be stored.
	 * @param width The width of the buffer.
	 * @param height The height of the buffer.
	 * @note You can not do anything with the content of the buffer, as the blitter can store non-pixel data in it too!
	 */
	virtual void CopyToBuffer(const void *video, void *dst, int width, int height) = 0;

	/**
	 * Copy from the screen to a buffer in a palette format for 8bpp and RGBA format for 32bpp.
	 * @param video The destination pointer (video-buffer).
	 * @param dst The buffer in which the data will be stored.
	 * @param width The width of the buffer.
	 * @param height The height of the buffer.
	 * @param dst_pitch The pitch (byte per line) of the destination buffer.
	 */
	virtual void CopyImageToBuffer(const void *video, void *dst, int width, int height, int dst_pitch) = 0;

	/**
	 * Scroll the videobuffer some 'x' and 'y' value.
	 * @param video The buffer to scroll into.
	 * @param left The left value of the screen to scroll.
	 * @param top The top value of the screen to scroll.
	 * @param width The width of the screen to scroll.
	 * @param height The height of the screen to scroll.
	 * @param scroll_x How much to scroll in X.
	 * @param scroll_y How much to scroll in Y.
	 */
	virtual void ScrollBuffer(void *video, int left, int top, int width, int height, int scroll_x, int scroll_y) = 0;

	/**
	 * Calculate how much memory there is needed for an image of this size in the video-buffer.
	 * @param width The width of the buffer-to-be.
	 * @param height The height of the buffer-to-be.
	 * @return The size needed for the buffer.
	 */
	virtual size_t BufferSize(uint width, uint height) = 0;

	/**
	 * Called when the 8bpp palette is changed; you should redraw all pixels on the screen that
	 *  are equal to the 8bpp palette indexes 'first_dirty' to 'first_dirty + count_dirty'.
	 * @param palette The new palette.
	 */
	virtual void PaletteAnimate(const Palette &palette) = 0;

	/**
	 * Check if the blitter uses palette animation at all.
	 * @return True if it uses palette animation.
	 */
	virtual Blitter::PaletteAnimation UsePaletteAnimation() = 0;

	/**
	 * Does this blitter require a separate animation buffer from the video backend?
	 * @return \c true when the backend uses a separate buffer for animation.
	 */
	virtual bool NeedsAnimationBuffer()
	{
		return false;
	}

	/**
	 * Get the name of the blitter, the same as the Factory-instance returns.
	 * @return The name.
	 */
	virtual const char *GetName() const = 0;

	/**
	 * Post resize event
	 */
	virtual void PostResize() { };

	template <typename SetPixelT> void DrawLineGeneric(int x, int y, int x2, int y2, int screen_width, int screen_height, int width, int dash, SetPixelT set_pixel);
};

#endif /* BLITTER_BASE_HPP */
