/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file peep_pose_console.cpp Test commands that pose road vehicles, stop them in a turn and shoot parts of the map, so a check of a vehicle set's art can cut each
 * view at the place the game reports instead of searching screenshots for it. Hidden unless the game started with PEEPS_TEST=1.
 */

#include "../stdafx.h"
#include "peep_console.h"
#include "../console_func.h"
#include "../direction_func.h"
#include "../engine_base.h"
#include "../fileio_type.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../roadveh.h"
#include "../screenshot.h"
#include "../tile_map.h"
#include "../vehicle_base.h"
#include "../viewport_func.h"
#include "../zoom_func.h"

#include "../safeguards.h"

static const std::array<std::string_view, 8> DIRECTION_NAMES = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};

static std::optional<Direction> ParseDirection(std::string_view name)
{
	for (size_t i = 0; i < DIRECTION_NAMES.size(); i++) {
		if (DIRECTION_NAMES[i] == name) return static_cast<Direction>(i);
	}
	return std::nullopt;
}

/**
 * Give a part the image and screen box of its place and direction now, as driving on screen would. Off screen the game keeps both, so a shot
 * would draw the part's old view where it last stood.
 */
static void RefreshDrawn(RoadVehicle *u)
{
	u->UpdateDeltaXY();
	VehicleSpriteSeq seq;
	u->UpdateImageStateUsingMapDirection(seq);
	u->sprite_seq = seq;
	u->UpdateSpriteSeqBound();
	u->Vehicle::UpdateViewport(true);
}

/**
 * Put each part of a road vehicle on its own tile's middle, all facing one way, and stop it there. The parts keep the bounding boxes and images
 * the game gives that direction, so a turn view, which driving shows for a few ticks, stands still. Nothing drives a posed vehicle again.
 */
static bool ConPeepsVehPose(std::span<std::string_view> argv)
{
	if (argv.size() < 5 || argv.size() % 2 == 0) {
		IConsolePrint(CC_HELP, "Pose a road vehicle, one tile per part, facing one way, stopped. Usage: 'peeps_vehpose <vehicle> <N | NE | ... | NW> <x> <y> [<x> <y>]...'.");
		return true;
	}
	RoadVehicle *front = RoadVehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[1]).value_or(UINT32_MAX)});
	const std::optional<Direction> direction = ParseDirection(argv[2]);
	if (front == nullptr || !front->IsFrontEngine() || !direction.has_value()) {
		IConsolePrint(CC_ERROR, "Needs a road vehicle's front and a direction.");
		return true;
	}
	std::vector<TileIndex> tiles;
	for (size_t i = 3; i + 1 < argv.size(); i += 2) {
		const std::optional<uint> x = ParseArg<uint>(argv[i]);
		const std::optional<uint> y = ParseArg<uint>(argv[i + 1]);
		if (!x.has_value() || !y.has_value() || *x >= Map::SizeX() || *y >= Map::SizeY()) {
			IConsolePrint(CC_ERROR, "Tile {} {} is off the map.", argv[i], argv[i + 1]);
			return true;
		}
		tiles.push_back(TileXY(*x, *y));
	}
	size_t parts = 0;
	bool in_station = front->current_order.IsType(OT_LOADING);
	for (const RoadVehicle *u = front; u != nullptr; u = u->Next()) {
		in_station |= IsTileType(u->tile, TileType::Station);
		parts++;
	}
	/* Moving a part off a stop would leave its bay or lane held for good. */
	if (in_station) {
		IConsolePrint(CC_ERROR, "Vehicle {} stands in a station.", front->index);
		return true;
	}
	if (tiles.size() != parts) {
		IConsolePrint(CC_ERROR, "Vehicle {} has {} parts, so it needs {} tiles.", front->index, parts, parts);
		return true;
	}

	front->vehstatus.Set(VehState::Stopped);
	size_t n = 0;
	for (RoadVehicle *u = front; u != nullptr; u = u->Next(), n++) {
		u->vehstatus.Reset(VehState::Hidden);
		/* JGR caches whether a vehicle draws. */
		u->UpdateIsDrawn();
		u->direction = *direction;
		/* A plain road state, so nothing reads the posed part as still in its depot. */
		u->state = DiagDirToDiagTrackdir(DiagDirection::NE);
		u->frame = 0;
		u->x_pos = TileX(tiles[n]) * TILE_SIZE + TILE_SIZE / 2;
		u->y_pos = TileY(tiles[n]) * TILE_SIZE + TILE_SIZE / 2;
		u->z_pos = GetSlopePixelZ(u->x_pos, u->y_pos, true);
		u->tile = tiles[n];
		u->UpdatePosition();
		RefreshDrawn(u);
	}
	return true;
}

/** Ticks a vehicle may drive looking for its turn, under four minutes of play. */
static constexpr uint TURN_TICKS = 8000;

/**
 * Drive a road vehicle on its orders until its front first leans into a turn the asked way, then stop it there, so a picture holds a tractor
 * turning while its trailer still runs straight. The ticks run inside the command, so nothing else moves meanwhile.
 */
static bool ConPeepsVehTurn(std::span<std::string_view> argv)
{
	if (argv.size() != 3 || (argv[2] != "left" && argv[2] != "right")) {
		IConsolePrint(CC_HELP, "Drive a road vehicle until its front starts a turn, then stop it. Usage: 'peeps_vehturn <vehicle> <left | right>'.");
		return true;
	}
	RoadVehicle *front = RoadVehicle::GetIfValid(VehicleID{ParseArg<uint32_t>(argv[1]).value_or(UINT32_MAX)});
	if (front == nullptr || !front->IsFrontEngine()) {
		IConsolePrint(CC_ERROR, "Needs a road vehicle's front.");
		return true;
	}
	/* Directions count clockwise, so a step up is a right turn. */
	const DirDiff wanted = argv[2] == "right" ? DirDiff::Right45 : DirDiff::Left45;
	front->vehstatus.Reset(VehState::Stopped);
	Direction before = front->direction;
	const VehicleID id = front->index;
	for (uint ticks = 1; ticks <= TURN_TICKS; ticks++) {
		if (!front->Tick()) {
			IConsolePrint(CC_ERROR, "Vehicle {} crashed and is gone.", id);
			return true;
		}
		const Direction now = front->direction;
		if (now == before) continue;
		if (!IsDiagonalDirection(now) && DirDifference(now, before) == wanted) {
			front->vehstatus.Set(VehState::Stopped);
			front->cur_speed = 0;
			for (RoadVehicle *u = front; u != nullptr; u = u->Next()) RefreshDrawn(u);
			IConsolePrint(CC_DEFAULT, "turn {} {} after {} ticks", front->index, argv[2], ticks);
			return true;
		}
		before = now;
	}
	front->vehstatus.Set(VehState::Stopped);
	IConsolePrint(CC_ERROR, "Vehicle {} made no {} turn in {} ticks.", front->index, argv[2], TURN_TICKS);
	return true;
}

/**
 * Shoot the part of the map that holds a tile rectangle at a zoom, and note beside the picture, in a .txt of its name, where each road vehicle
 * part's sprite origin falls in it, the place its sprite's own offsets count from. The picture is written after the commands run, and the notes
 * after the picture, ending in an "end" line.
 */
static bool ConPeepsVehShot(std::span<std::string_view> argv)
{
	if (argv.size() != 7) {
		IConsolePrint(CC_HELP, "Shoot a tile rectangle and print each road vehicle part's sprite origin in it. Usage: 'peeps_vehshot <normal | 2x | 4x> <x0> <y0> <x1> <y1> <name>'.");
		return true;
	}
	ZoomLevel zoom;
	if (argv[1] == "normal") {
		zoom = ZoomLevel::Normal;
	} else if (argv[1] == "2x") {
		zoom = ZoomLevel::In2x;
	} else if (argv[1] == "4x") {
		zoom = ZoomLevel::In4x;
	} else {
		IConsolePrint(CC_ERROR, "Zoom must be normal, 2x or 4x.");
		return true;
	}
	std::array<uint, 4> corners;
	for (size_t i = 0; i < corners.size(); i++) {
		const std::optional<uint> value = ParseArg<uint>(argv[2 + i]);
		const uint size = i % 2 == 0 ? Map::SizeX() : Map::SizeY();
		if (!value.has_value() || *value >= size) {
			IConsolePrint(CC_ERROR, "Tile {} is off the map.", argv[2 + i]);
			return true;
		}
		corners[i] = *value;
	}
	const uint x0 = std::min(corners[0], corners[2]) * TILE_SIZE;
	const uint y0 = std::min(corners[1], corners[3]) * TILE_SIZE;
	const uint x1 = (std::max(corners[0], corners[2]) + 1) * TILE_SIZE;
	const uint y1 = (std::max(corners[1], corners[3]) + 1) * TILE_SIZE;

	/* The rectangle's west, east, north and south corners bound it on screen, with room above for what stands on its tiles. Edges sit on
	 * multiples of 16, so every zoom's pixels start on whole virtual units. */
	const int margin = 64 * ZOOM_BASE;
	const int left = (RemapCoords(x1, y0, 0).x - margin) & ~15;
	const int right = (RemapCoords(x0, y1, 0).x + margin) | 15;
	const int top = (RemapCoords(x0, y0, 0).y - 2 * margin) & ~15;
	const int bottom = (RemapCoords(x1, y1, 0).y + margin) | 15;
	std::string notes = fmt::format("area {} {}\n", UnScaleByZoom(right - left + 1, zoom), UnScaleByZoom(bottom - top + 1, zoom));
	uint noted = 0;
	for (RoadVehicle *front : RoadVehicle::Iterate()) {
		if (!front->IsFrontEngine()) continue;
		uint n = 0;
		for (RoadVehicle *u = front; u != nullptr; u = u->Next(), n++) {
			if (!u->IsDrawn()) continue;
			RefreshDrawn(u);
			/* As Vehicle::UpdateViewport places the sprite. */
			const Point pt = RemapCoords(u->x_pos + u->bounds.origin.x + u->bounds.offset.x, u->y_pos + u->bounds.origin.y + u->bounds.offset.y, u->z_pos);
			if (pt.x < left || pt.x > right || pt.y < top || pt.y > bottom) continue;
			fmt::format_to(std::back_inserter(notes), "part {} {} {} {} {} {}\n", front->index, n, Engine::Get(u->engine_type)->grf_prop.local_id,
					DIRECTION_NAMES[to_underlying(u->direction)], UnScaleByZoom(pt.x - left, zoom), UnScaleByZoom(pt.y - top, zoom));
			noted++;
		}
	}
	notes += "end\n";
	MakeAreaScreenshot(argv[6], left, top, right - left + 1, bottom - top + 1, zoom, [name = std::string{argv[6]}, notes = std::move(notes), noted](bool written, std::string_view path) {
		if (!written) {
			IConsolePrint(CC_ERROR, "Shot {} failed.", name);
			return;
		}
		const std::string notes_path = fmt::format("{}.txt", path.substr(0, path.rfind('.')));
		std::optional<FileHandle> file = FileHandle::Open(notes_path, "w");
		if (!file.has_value()) {
			IConsolePrint(CC_ERROR, "Cannot write {}.", notes_path);
			return;
		}
		fmt::print(*file, "{}", notes);
		IConsolePrint(CC_DEFAULT, "shot {} with {} parts", path, noted);
	});
	return true;
}

void RegisterPeepPoseCommands()
{
	IConsole::CmdRegister("peeps_vehpose", ConPeepsVehPose, ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_vehturn", ConPeepsVehTurn, ConHookPeepsTestNoNetwork);
	IConsole::CmdRegister("peeps_vehshot", ConPeepsVehShot, ConHookPeepsTestNoNetwork);
}
