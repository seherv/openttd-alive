/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file yapf_road.cpp The road pathfinding. */

#include "../../stdafx.h"
#include "yapf.hpp"
#include "yapf_node_road.hpp"
#include "../../roadstop_base.h"
#include "../../vehicle_func.h"

#include "../../road_bay.h"
#include "../../road_light.h"
#include "../../peeps/peep_van.h"
#include "../../safeguards.h"

/**
 * This used to be MAX_MAP_SIZE, but is now its own constant.
 * This is due to the addition of the extra-large maps patch,
 * which increases MAX_MAP_SIZE by several orders of magnitude.
 * This is no longer a sensible value for pathfinding as it
 * leads to major performance issues if a path is not found.
 */
const uint MAX_RV_PF_TILES = 1 << 11;

const uint MAX_RV_LEADER_TARGETS = 4;

/** Where a company van crossing a junction turns round to drive back out the way it came (IsPeepVanTurnTile). */
struct VanJunctionTurn {
	Trackdir in = INVALID_TRACKDIR;   ///< The trackdir it crosses the junction on first, straight on where it can.
	Trackdir back = INVALID_TRACKDIR; ///< The trackdir it crosses it on after turning round at its far edge.
};

/** The ways out of the junction a company van stands on, once it has turned round there, and what the turn costs. */
struct VanOwnTileTurn {
	TileIndex tile = INVALID_TILE;
	TrackdirBits outs = TRACKDIR_BIT_NONE;
	int cost = 0;
};

/** The turn van @p v can make on junction @p tile, entered heading @p heading, or none for a vehicle or tile that allows none. */
static VanJunctionTurn FindVanJunctionTurn(const RoadVehicle *v, TileIndex tile, DiagDirection heading)
{
	if (v == nullptr || !v->IsCompanyVan() || !IsPeepVanTurnTile(tile)) return {};
	const TrackdirBits trackdirs = GetTrackdirBitsForRoad(tile, RoadTramType::Road);
	const TrackdirBits ins = trackdirs & DiagdirReachesTrackdirs(heading);
	if (ins == TRACKDIR_BIT_NONE) return {};
	const Trackdir straight = DiagDirToDiagTrackdir(heading);
	const Trackdir in = HasTrackdir(ins, straight) ? straight : FindFirstTrackdir(ins);
	const DiagDirection turned = ReverseDiagDir(TrackdirToExitdir(in));
	const DiagDirection out = ReverseDiagDir(heading);
	for (TrackdirBits backs = trackdirs & DiagdirReachesTrackdirs(turned); backs != TRACKDIR_BIT_NONE; backs = KillFirstBit(backs)) {
		const Trackdir back = FindFirstTrackdir(backs);
		if (TrackdirToExitdir(back) == out) return {in, back};
	}
	return {};
}

/** The limit of the road @p v drives on @p tile in road vehicle speed units, 0 for none. */
static int RoadLimit(const RoadVehicle *v, TileIndex tile)
{
	const RoadType roadtype = GetRoadType(tile, GetRoadTramType(v->roadtype));
	return roadtype == INVALID_ROADTYPE ? 0 : GetRoadTypeInfo(roadtype)->max_speed;
}

/**
 * @p cost in tiles of a road held to @p limit, as tiles at the top speed of @p v (DESIGN.md Routes by driving time).
 * Lights, bends and stops scale too, so among roads of one speed the pick is the same as by distance.
 */
static int DrivingTimeCost(const RoadVehicle *v, int cost, int limit)
{
	const int top_speed = std::min<int>(v->vcache.cached_max_speed, v->current_order.GetMaxSpeed() * 2);
	if (limit == 0 || limit >= top_speed) return cost;
	return static_cast<int>(static_cast<int64_t>(cost) * top_speed / limit);
}

template <class Types>
class CYapfCostRoadT {
public:
	typedef typename Types::Tpf Tpf; ///< pathfinder (derived from THIS class)
	typedef typename Types::TrackFollower TrackFollower; ///< track follower helper
	typedef typename Types::NodeList::Item Node; ///< this will be our node type
	typedef typename Node::Key Key; ///< key to hash tables

protected:
	int max_cost;

	CYapfCostRoadT() : max_cost(0) {};

	/** @copydoc CYapfBaseT::Yapf */
	Tpf &Yapf()
	{
		/* use two lines to avoid false-positive Undefined Behavior Sanitizer warnings when alignof(Tpf) > alignof(*this) and *this does not meet alignof(Tpf) */
		Tpf *p = static_cast<Tpf *>(this);
		return *p;
	}

	/** @p cost on a road held to @p limit, as driving time unless the search counts tiles. */
	inline int AtRoadSpeed(int cost, int limit)
	{
		if constexpr (!Types::PfDestination::BY_DRIVING_TIME) return cost;
		return DrivingTimeCost(Yapf().GetVehicle(), cost, limit);
	}

	/** What the @p tiles of the bridge or tunnel behind its head @p head cost. */
	inline int SkippedTilesCost(TileIndex head, int tiles)
	{
		if (tiles == 0) return 0;
		int limit = RoadLimit(Yapf().GetVehicle(), head);
		if (IsBridgeTile(head)) {
			const int bridge_limit = GetBridgeSpec(GetBridgeType(head))->speed * 2;
			limit = limit == 0 ? bridge_limit : std::min(limit, bridge_limit);
		}
		return AtRoadSpeed(tiles * YAPF_TILE_LENGTH, limit);
	}

	int SlopeCost(TileIndex tile, TileIndex next_tile, Trackdir)
	{
		/* height of the center of the current tile */
		int x1 = TileX(tile) * TILE_SIZE;
		int y1 = TileY(tile) * TILE_SIZE;
		int z1 = GetSlopePixelZ(x1 + TILE_SIZE / 2, y1 + TILE_SIZE / 2, true);

		/* height of the center of the next tile */
		int x2 = TileX(next_tile) * TILE_SIZE;
		int y2 = TileY(next_tile) * TILE_SIZE;
		int z2 = GetSlopePixelZ(x2 + TILE_SIZE / 2, y2 + TILE_SIZE / 2, true);

		if (z2 - z1 > 1) {
			/* Slope up */
			return Yapf().PfGetSettings().road_slope_penalty;
		}
		return 0;
	}

	/**
	 * Return one tile cost.
	 * @param tile The tile to consider.
	 * @param trackdir The direction of travel.
	 * @return The cost.
	 */
	inline int OneTileCost(TileIndex tile, Trackdir trackdir, const TrackFollower *tf)
	{
		int cost = 0;

		bool predicted_occupied = false;
		for (uint i = 0; i < MAX_RV_LEADER_TARGETS && Yapf().leader_targets[i] != INVALID_TILE; ++i) {
			if (Yapf().leader_targets[i] != tile) continue;
			cost += Yapf().PfGetSettings().road_curve_penalty;
			predicted_occupied = true;
			break;
		}

		/* set base cost */
		if (IsRoadHalfPieceJunctionTurn(tile, TrackdirToTrack(trackdir))) {
			/* A junction's extra track turns at its joint, 90 degrees on a V tile and 135 on a mixed one (DESIGN.md Diagonal roads, Junctions). */
			const bool hairpin = IsRoadHalfPieceMixedTile(tile);
			cost += (hairpin ? YAPF_TILE_CORNER_LENGTH : YAPF_TILE_LENGTH) + Yapf().PfGetSettings().road_curve_penalty * (hairpin ? 2 : 1);
		} else if (IsDiagonalTrackdir(trackdir)) {
			cost += YAPF_TILE_LENGTH;
			switch (GetTileType(tile)) {
				case TileType::Road:
					/* Increase the cost for level crossings */
					if (IsLevelCrossing(tile)) {
						cost += Yapf().PfGetSettings().road_crossing_penalty;
					}
					break;

				case TileType::Station: {
					if (IsRoadWaypoint(tile)) break;
					/* A vehicle that does not stop at a lay-by drives past whatever stands in it. */
					if (Yapf().GetVehicle() != nullptr && IsLayByTile(tile) && !CallsAtLayBy(Yapf().GetVehicle(), tile)) break;
					const RoadStop *rs = RoadStop::GetByTile(tile, GetRoadStopType(tile));
					if (IsDriveThroughStopTile(tile)) {
						/* Both ways start on the stop the vehicle weighs turning at, so neither pays that stop's penalty. */
						if (&rs->GetEntry(DiagDirection::NE) != Yapf().own_stop) cost += Yapf().PfGetSettings().road_stop_penalty;
						DiagDirection dir = TrackdirToExitdir(trackdir);
						if (!RoadStop::IsDriveThroughRoadStopContinuation(tile, tile - TileOffsByDiagDir(dir))) {
							/* When we're the first road stop in a 'queue' of them we increase
							 * cost based on the fill percentage of the whole queue. */
							const RoadStop::Entry &entry = rs->GetEntry(dir);
							if (GetDriveThroughStopDisallowedRoadDirections(tile) != DRD_NONE && !tf->IsTram()) {
								cost += (entry.GetOccupied() + rs->GetEntry(ReverseDiagDir(dir)).GetOccupied()) * Yapf().PfGetSettings().road_stop_occupied_penalty / (2 * entry.GetLength());
							} else {
								cost += entry.GetOccupied() * Yapf().PfGetSettings().road_stop_occupied_penalty / entry.GetLength();
							}
						}

						if (predicted_occupied) {
							cost += Yapf().PfGetSettings().road_stop_occupied_penalty;
						}
					} else {
						/* Increase cost for filled road stops */
						cost += Yapf().PfGetSettings().road_stop_bay_occupied_penalty * (!rs->IsFreeBay(0) + !rs->IsFreeBay(1)) / 2;
						if (predicted_occupied) {
							cost += Yapf().PfGetSettings().road_stop_bay_occupied_penalty;
						}
					}

					break;
				}

				default:
					break;
			}
		} else if (IsRoadHalfPieceTile(tile) && !IsLoneRoadHalfPieceTile(tile)) {
			/* A piece bends only where it meets a straight road, for half a corner each, and a lone one costs as the stock corner it is (DESIGN.md Diagonal roads).
			 * Piece to piece is free, even at a right angle. */
			cost += YAPF_TILE_CORNER_LENGTH;
			const RoadBits edges = RoadHalfPiecesToRoadBits(TrackToTrackBits(TrackdirToTrack(trackdir)));
			for (DiagDirection edge : EnumRange(DiagDirection::End)) {
				if (edges.Any(DiagDirToRoadBits(edge)) && !RoadHalfPieceContinuesAcross(tile, edge)) cost += Yapf().PfGetSettings().road_curve_penalty / 2;
			}
		} else {
			/* non-diagonal trackdir */
			cost = YAPF_TILE_CORNER_LENGTH + Yapf().PfGetSettings().road_curve_penalty;
		}
		cost += RoadLightPenalty(tile);
		return cost;
	}

public:
	inline void SetMaxCost(int max_cost)
	{
		this->max_cost = max_cost;
	}

	/**
	 * Called by YAPF to calculate the cost from the origin to the given node.
	 *  Calculates only the cost of given node, adds it to the parent node cost
	 *  and stores the result into Node::cost member
	 */
	inline bool PfCalcCost(Node &n, const TrackFollower *tf)
	{
		/* The step into this segment can cross a bridge to a junction on its far head. */
		int segment_cost = SkippedTilesCost(tf->old_tile, tf->tiles_skipped);
		if (n.turn_in != INVALID_TRACKDIR) segment_cost += AtRoadSpeed(PeepVanTurnCost(), RoadLimit(Yapf().GetVehicle(), n.key.tile));

		uint tiles = 0;
		/* start at n.key.tile / n.key.td and walk to the end of segment */
		TileIndex tile = n.key.tile;
		Trackdir trackdir = n.key.td;
		int parent_cost = (n.parent != nullptr) ? n.parent->cost : 0;

		for (;;) {
			/* base tile cost depending on distance between edges */
			const int road_limit = RoadLimit(Yapf().GetVehicle(), tile);
			segment_cost += AtRoadSpeed(Yapf().OneTileCost(tile, trackdir, tf), road_limit);

			/* we have reached the vehicle's destination - segment should end here to avoid target skipping */
			if (Yapf().PfDetectDestinationTile(tile, trackdir)) break;

			/* Finish if we already exceeded the maximum path cost (i.e. when
			 * searching for the nearest depot). */
			if (this->max_cost > 0 && (parent_cost + segment_cost) > this->max_cost) {
				return false;
			}

			/* stop if we have just entered the depot */
			if (IsRoadDepotTile(tile) && trackdir == DiagDirToDiagTrackdir(ReverseDiagDir(GetRoadDepotDirection(tile)))) {
				/* next time we will reverse and leave the depot */
				break;
			}

			/* if there are no reachable trackdirs on new tile, we have end of road */
			TrackFollower follower_local{Yapf().GetVehicle()};
			if (!follower_local.Follow(tile, trackdir)) break;

			tiles += follower_local.tiles_skipped + 1;

			/* if there are more trackdirs available & reachable, we are at the end of segment */
			if (KillFirstBit(follower_local.new_td_bits) != TRACKDIR_BIT_NONE) break;
			if (tiles > MAX_RV_PF_TILES) break;

			/* The bridge or tunnel tiles crossed count here, or in the next segment when this one ends before them. */
			segment_cost += SkippedTilesCost(tile, follower_local.tiles_skipped);

			Trackdir new_td = (Trackdir)FindFirstBit(follower_local.new_td_bits);

			/* stop if RV is on simple loop with no junctions */
			if (follower_local.new_tile == n.key.tile && new_td == n.key.td) return false;

			/* add hilly terrain penalty */
			segment_cost += AtRoadSpeed(Yapf().SlopeCost(tile, follower_local.new_tile, trackdir), road_limit);

			/* move to the next tile */
			tile = follower_local.new_tile;
			trackdir = new_td;
		}

		/* save end of segment back to the node */
		n.segment_last_tile = tile;
		n.segment_last_td = trackdir;

		/* save also tile cost */
		n.cost = parent_cost + segment_cost;
		return true;
	}
};


template <class Types>
class CYapfDestinationAnyDepotRoadT {
public:
	static constexpr bool BY_DRIVING_TIME = false;

	typedef typename Types::Tpf Tpf; ///< the pathfinder class (derived from THIS class)
	typedef typename Types::TrackFollower TrackFollower;
	typedef typename Types::NodeList::Item Node; ///< this will be our node type
	typedef typename Node::Key Key; ///< key to hash tables

	/** @copydoc CYapfBaseT::Yapf */
	Tpf &Yapf()
	{
		return *static_cast<Tpf *>(this);
	}

	/** @copydoc CYapfBaseT::PfDetectDestinationFunc */
	inline bool PfDetectDestination(Node &n)
	{
		return IsRoadDepotTile(n.segment_last_tile);
	}

	/** @copydoc CYapfBaseT::PfDetectDestinationTileFunc */
	inline bool PfDetectDestinationTile(TileIndex tile, [[maybe_unused]] Trackdir td)
	{
		return IsRoadDepotTile(tile);
	}

	/** @copydoc CYapfBaseT::PfCalcEstimateFunc */
	inline bool PfCalcEstimate(Node &n)
	{
		n.estimate = n.cost;
		return true;
	}
};


template <class Types>
class CYapfDestinationTileRoadT {
public:
	static constexpr bool BY_DRIVING_TIME = true;

	typedef typename Types::Tpf Tpf; ///< the pathfinder class (derived from THIS class)
	typedef typename Types::TrackFollower TrackFollower;
	typedef typename Types::NodeList::Item Node; ///< this will be our node type
	typedef typename Node::Key Key; ///< key to hash tables

protected:
	TileIndex dest_tile;
	TrackdirBits dest_trackdirs;
	StationID dest_station;
	StationType station_type;
	bool non_artic;

public:
	void SetDestination(const RoadVehicle *v)
	{
		auto set_trackdirs = [&]() {
			DiagDirection dir = v->current_order.GetRoadVehTravelDirection();
			this->dest_trackdirs = (dir == DiagDirection::Invalid) ? INVALID_TRACKDIR_BIT : TrackdirToTrackdirBits(DiagDirToDiagTrackdir(dir));
		};
		if (v->current_order.IsType(OT_GOTO_STATION)) {
			this->dest_station   = v->current_order.GetDestination().ToStationID();
			set_trackdirs();
			this->station_type   = v->IsBus() ? StationType::Bus : StationType::Truck;
			this->dest_tile      = CalcClosestStationTile(this->dest_station, v->tile, this->station_type);
			this->non_artic      = !v->HasArticulatedPart();
		} else if (v->current_order.IsType(OT_GOTO_WAYPOINT)) {
			this->dest_station   = v->current_order.GetDestination().ToStationID();
			set_trackdirs();
			this->station_type   = StationType::RoadWaypoint;
			this->dest_tile      = CalcClosestStationTile(this->dest_station, v->tile, this->station_type);
			this->non_artic      = !v->HasArticulatedPart();
		} else {
			this->dest_station   = StationID::Invalid();
			this->dest_tile      = (v->dest_tile == INVALID_TILE) ? TileIndex{} : v->dest_tile;
			this->dest_trackdirs = GetTileTrackdirBits(this->dest_tile, TransportType::Road, GetRoadTramType(v->roadtype));
		}
	}

	const Station *GetDestinationStation() const
	{
		return this->dest_station != StationID::Invalid() ? Station::GetIfValid(this->dest_station) : nullptr;
	}

protected:
	/** @copydoc CYapfBaseT::Yapf */
	Tpf &Yapf()
	{
		return *static_cast<Tpf *>(this);
	}

public:
	/** @copydoc CYapfBaseT::PfDetectDestinationFunc */
	inline bool PfDetectDestination(Node &n)
	{
		return this->PfDetectDestinationTile(n.segment_last_tile, n.segment_last_td);
	}

	/** @copydoc CYapfBaseT::PfDetectDestinationTileFunc */
	inline bool PfDetectDestinationTile(TileIndex tile, Trackdir td)
	{
		if (this->dest_station != StationID::Invalid()) {
			return IsTileType(tile, TileType::Station) &&
				GetStationIndex(tile) == this->dest_station &&
				(this->station_type == GetStationType(tile)) &&
				(this->non_artic || IsDriveThroughStopTile(tile)) &&
				(this->dest_trackdirs == INVALID_TRACKDIR_BIT ||
				(IsDriveThroughStopTile(tile) ? HasTrackdir(this->dest_trackdirs, td) : HasTrackdir(this->dest_trackdirs, DiagDirToDiagTrackdir(ReverseDiagDir(GetBayRoadStopDir(tile))))));
		}

		return tile == this->dest_tile && HasTrackdir(this->dest_trackdirs, td);
	}

	/** @copydoc CYapfBaseT::PfCalcEstimateFunc */
	inline bool PfCalcEstimate(Node &n)
	{
		if (this->PfDetectDestination(n)) {
			n.estimate = n.cost;
			return true;
		}

		n.estimate = n.cost + OctileDistanceCost(n.segment_last_tile, n.segment_last_td, this->dest_tile);
		assert(n.estimate >= n.parent->estimate);
		return true;
	}
};

template <class Types>
class CYapfFollowRoadT {
public:
	typedef typename Types::Tpf Tpf; ///< the pathfinder class (derived from THIS class)
	typedef typename Types::TrackFollower TrackFollower;
	typedef typename Types::NodeList::Item Node; ///< this will be our node type
	typedef typename Node::Key Key; ///< key to hash tables

protected:
	/** @copydoc CYapfBaseT::Yapf */
	inline Tpf &Yapf()
	{
		return *static_cast<Tpf *>(this);
	}

public:

	/** @copydoc CYapfBaseT::PfFollowNodeFunc */
	inline void PfFollowNode(Node &old_node)
	{
		TrackFollower follower{Yapf().GetVehicle()};
		if (!follower.Follow(old_node.segment_last_tile, old_node.segment_last_td)) return;
		Yapf().AddMultipleNodes(&old_node, follower);

		/* A skipped tile means a bridge or tunnel, and the same tile a turn at a dead end. */
		if (follower.tiles_skipped != 0 || follower.new_tile == old_node.segment_last_tile) return;
		const VanJunctionTurn turn = FindVanJunctionTurn(Yapf().GetVehicle(), follower.new_tile, follower.exitdir);
		if (turn.in == INVALID_TRACKDIR) return;
		Node &n = Yapf().CreateNewNode();
		n.Set(&old_node, follower.new_tile, turn.back, true);
		n.turn_in = turn.in;
		Yapf().AddNewNode(n, follower);
	}

	/** @copydoc CYapfBaseT::TransportTypeCharFunc */
	inline char TransportTypeChar() const
	{
		return 'r';
	}

	/**
	 * Caches a van's turn on junction @p n as three steps on its tile: the way across, the turn at its far edge, which ChooseRoadVehTrackdir
	 * makes, and the way back across.
	 */
	static void PushVanJunctionTurn(RoadVehPathCache &path_cache, const Node &n)
	{
		path_cache.push_front(n.GetTile(), n.GetTrackdir());
		path_cache.push_front(n.GetTile(), RoadVehTurnTrackdir(TrackdirToExitdir(n.turn_in)));
		path_cache.push_front(n.GetTile(), n.turn_in);
	}

	static Trackdir stChooseRoadTrack(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir, bool &path_found, RoadVehPathCache &path_cache)
	{
		Tpf pf;
		return pf.ChooseRoadTrack(v, tile, enterdir, path_found, path_cache);
	}

	inline Trackdir ChooseRoadTrack(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir, bool &path_found, RoadVehPathCache &path_cache)
	{
		/* Handle special case - when next tile is destination tile.
		 * However, when going to a station the (initial) destination
		 * tile might not be a station, but a junction, in which case
		 * this method forces the vehicle to jump in circles. */
		if (tile == v->dest_tile && !v->current_order.IsType(OT_GOTO_STATION)) {
			/* choose diagonal trackdir reachable from enterdir */
			return DiagDirToDiagTrackdir(enterdir);
		}
		/* our source tile will be the next vehicle tile (should be the given one) */
		TileIndex src_tile = tile;
		/* get available trackdirs on the start tile */
		TrackdirBits src_trackdirs = GetTrackdirBitsForRoad(tile, GetRoadTramType(v->roadtype));
		/* select reachable trackdirs only */
		src_trackdirs &= DiagdirReachesTrackdirs(enterdir);

		/* set origin and destination nodes */
		Yapf().SetOrigin(src_tile, src_trackdirs);
		Yapf().SetDestination(v);
		/* A van that already turned on this tile is on it, and goes on from there. */
		if (tile != v->tile) Yapf().origin_turn = FindVanJunctionTurn(v, tile, enterdir);

		bool multiple_targets = false;
		TileArea non_cached_area;
		const Station *st = Yapf().GetDestinationStation();
		if (st) {
			const RoadStop *stop = st->GetPrimaryRoadStop(v);
			if (stop != nullptr && (IsDriveThroughStopTile(stop->xy) || stop->GetNextRoadStop(v) != nullptr)) {
				multiple_targets = true;
				non_cached_area = v->IsBus() ? st->bus_station : st->truck_station;
				non_cached_area.Expand(YAPF_ROADVEH_PATH_CACHE_DESTINATION_LIMIT);
			}
		}

		Yapf().leader_targets[0] = INVALID_TILE;
		if (multiple_targets && non_cached_area.Contains(tile)) {
			/* Destination station has at least 2 usable road stops, or first is a drive-through stop,
			 * check for other vehicles heading to the same destination directly in front */
			for (uint i = 1; i < MAX_RV_LEADER_TARGETS; ++i) {
				Yapf().leader_targets[i] = INVALID_TILE;
			}

			const RoadVehicle *origin_vehicle = v;
			for (const RoadVehicle *u : VehiclesOnTile<VehicleType::Road>(tile)) {
				const RoadVehicle *front = u->First();
				if (front == origin_vehicle) continue;

				/* only consider vehicles going to the same station as us */
				if (!front->current_order.IsType(OT_GOTO_STATION) || origin_vehicle->current_order.GetDestination() != front->current_order.GetDestination()) continue;

				TileIndex ti = u->tile + TileOffsByDir(u->direction);

				auto &targets = Yapf().leader_targets;
				for (uint i = 0; i < MAX_RV_LEADER_TARGETS; i++) {
					if (targets[i] == INVALID_TILE) {
						targets[i] = ti;
						break;
					}
					if (targets[i] == ti) {
						break;
					}
				}
			}
		}

		/* find the best path */
		path_found = Yapf().FindPath(v);

		/* if path not found - return INVALID_TRACKDIR */
		Trackdir next_trackdir = INVALID_TRACKDIR;
		Node *node = Yapf().GetBestNode();
		if (node != nullptr) {
			/* path was found or at least suggested
			 * walk through the path back to its origin */
			uint pushes = 0;
			std::vector<uint> turn_pushes;
			while (node->parent != nullptr) {
				if (node->turn_in != INVALID_TRACKDIR) {
					turn_pushes.push_back(pushes);
					PushVanJunctionTurn(path_cache, *node);
					pushes += 3;
				} else if (node->GetIsChoice()) {
					path_cache.push_front(node->GetTile(), node->GetTrackdir());
					pushes++;
				}
				node = node->parent;
			}
			/* return trackdir from the best origin node (one of start nodes) */
			Node &best_next_node = *node;
			assert(best_next_node.GetTile() == tile);
			next_trackdir = best_next_node.GetTrackdir();
			if (best_next_node.turn_in != INVALID_TRACKDIR) {
				/* The van crosses the junction first, so the turn and its way back wait in the cache. */
				path_cache.push_front(tile, best_next_node.GetTrackdir());
				path_cache.push_front(tile, RoadVehTurnTrackdir(TrackdirToExitdir(best_next_node.turn_in)));
				pushes += 2;
				next_trackdir = best_next_node.turn_in;
			}
			/* A full cache drops its far end, and a turn cut there would cross the junction and not turn, so it goes whole. */
			for (uint turn : turn_pushes) {
				const uint depth = pushes - turn;
				if (depth <= RV_PATH_CACHE_SEGMENTS) continue;
				for (uint i = depth; i < RV_PATH_CACHE_SEGMENTS + 3; i++) path_cache.pop_back();
			}
			/* remove last element for the special case when tile == dest_tile */
			if (path_found && !path_cache.empty() && tile == v->dest_tile) {
				path_cache.pop_back();
			}
			path_cache.layout_ctr = _road_layout_change_counter;

			/* Check if target is a station, and cached path ends within 8 tiles of the dest tile */
			if (multiple_targets) {
				/* Destination station has at least 2 usable road stops, or first is a drive-through stop,
				 * trim end of path cache within a number of tiles of road stop tile area */
				while (!path_cache.empty() && non_cached_area.Contains(path_cache.back_tile())) {
					path_cache.pop_back();
				}
			}
		}
		return next_trackdir;
	}

	static bool stCheckReverse(const RoadVehicle *v, TileIndex tile, Trackdir td, int turn_time, int turn_detour)
	{
		Tpf pf;
		const int turn_cost = turn_time + DrivingTimeCost(v, turn_detour, RoadLimit(v, tile));
		return pf.CheckReverse(v, tile, td, turn_cost);
	}

	/**
	 * Whether the vehicle's best path starts by turning back on its tile, as rail weighs reversing at its origin.
	 * @param v Vehicle.
	 * @param tile Tile of the vehicle.
	 * @param td Trackdir of the vehicle.
	 * @param reverse_cost What the turn costs over driving on.
	 * @return Whether the best path starts with the turn.
	 */
	inline bool CheckReverse(const RoadVehicle *v, TileIndex tile, Trackdir td, int reverse_cost)
	{
		Yapf().SetOrigin(tile, td, tile, ReverseTrackdir(td), reverse_cost);
		if (v->IsCompanyVan() && IsPeepVanTurnTile(tile)) {
			/* Turned round on a junction, a van can leave by any side it now faces, not only the one it came in by. */
			const TrackdirBits outs = DiagdirReachesTrackdirs(ReverseDiagDir(TrackdirToExitdir(td))) & GetTrackdirBitsForRoad(tile, GetRoadTramType(v->roadtype));
			Yapf().own_turn = {tile, outs & ~TrackdirToTrackdirBits(ReverseTrackdir(td)), reverse_cost};
		}
		Yapf().SetDestination(v);
		Yapf().leader_targets[0] = INVALID_TILE;
		if (IsDriveThroughStopTile(tile) && !IsRoadWaypoint(tile)) Yapf().own_stop = &RoadStop::GetByTile(tile, GetRoadStopType(tile))->GetEntry(DiagDirection::NE);

		if (!Yapf().FindPath(v)) return false;

		const Node *node = Yapf().GetBestNode();
		while (node->parent != nullptr) node = node->parent;
		return node->GetTrackdir() != td;
	}

	static FindDepotData stFindNearestDepot(const RoadVehicle *v, TileIndex tile, Trackdir td, int max_distance)
	{
		Tpf pf;
		return pf.FindNearestDepot(v, tile, td, max_distance);
	}

	/**
	 * Find the best depot for a road vehicle.
	 * @param v Vehicle
	 * @param tile Tile of the vehicle.
	 * @param td Trackdir of the vehicle.
	 * @param max_distance max length (penalty) for paths.
	 * @return Information about the result of the search.
	 */
	inline FindDepotData FindNearestDepot(const RoadVehicle *v, TileIndex tile, Trackdir td, int max_distance)
	{
		/* Set origin. */
		Yapf().SetOrigin(tile, TrackdirToTrackdirBits(td));
		Yapf().SetMaxCost(max_distance);

		/* Find the best path and return if no depot is found. */
		if (!Yapf().FindPath(v)) return FindDepotData();

		/* Return the cost of the best path and its depot. */
		Node *n = Yapf().GetBestNode();
		return FindDepotData(n->segment_last_tile, n->cost);
	}

	static FindDepotData stFindNearestDepotTwoWay(const RoadVehicle *v, TileIndex tile, Trackdir td, int reverse_cost)
	{
		Tpf pf;
		return pf.FindNearestDepotTwoWay(v, tile, td, reverse_cost);
	}

	/**
	 * Find the nearest depot for a road vehicle on a drive-through stop it can turn at, ahead of it or behind it. It
	 * counts tiles, where CheckReverse then picks the way there by driving time.
	 * @param v Vehicle.
	 * @param tile Tile of the vehicle.
	 * @param td Trackdir of the vehicle.
	 * @param reverse_cost What the turn costs over driving on.
	 * @return Information about the result of the search.
	 */
	inline FindDepotData FindNearestDepotTwoWay(const RoadVehicle *v, TileIndex tile, Trackdir td, int reverse_cost)
	{
		Yapf().SetOrigin(tile, td, tile, ReverseTrackdir(td), reverse_cost);
		Yapf().leader_targets[0] = INVALID_TILE;
		if (IsDriveThroughStopTile(tile) && !IsRoadWaypoint(tile)) Yapf().own_stop = &RoadStop::GetByTile(tile, GetRoadStopType(tile))->GetEntry(DiagDirection::NE);

		if (!Yapf().FindPath(v)) return FindDepotData();

		const Node *n = Yapf().GetBestNode();
		return FindDepotData(n->segment_last_tile, n->cost);
	}
};

template <class Tpf_, template <class Types> class Tdestination, template <class Types> class Torigin = CYapfOriginTileT>
struct CYapfRoad_TypesT {
	typedef CYapfRoad_TypesT<Tpf_, Tdestination, Torigin> Types;

	typedef Tpf_                              Tpf;
	typedef CFollowTrackRoad                  TrackFollower;
	typedef CRoadNodeList                     NodeList;
	typedef RoadVehicle                       VehicleType;
	typedef CYapfBaseT<Types>                 PfBase;
	typedef CYapfFollowRoadT<Types>           PfFollow;
	typedef Torigin<Types>                    PfOrigin;
	typedef Tdestination<Types>               PfDestination;
	typedef CYapfSegmentCostCacheNoneT<Types> PfCache;
	typedef CYapfCostRoadT<Types>             PfCost;
};

template <class Types>
struct CYapfRoadCommon : CYapfT<Types> {
	typedef typename Types::NodeList::Item Node;

	TileIndex leader_targets[MAX_RV_LEADER_TARGETS]; ///< the tiles targeted by vehicles in front of the current vehicle
	const RoadStop::Entry *own_stop = nullptr; ///< an entry of the drive-through stop the vehicle weighs turning at, shared by all its tiles
	VanJunctionTurn origin_turn; ///< A company van's turn on the junction it is about to enter, a start of its own.
	VanOwnTileTurn own_turn; ///< A company van's ways out of the junction it stands on after turning there, starts of their own.

	/** @copydoc CYapfBaseT::PfSetStartupNodesFunc */
	inline void PfSetStartupNodes()
	{
		this->Types::PfOrigin::PfSetStartupNodes();
		for (Trackdir out : SetTrackdirBitIterator(this->own_turn.outs)) {
			Node &n = this->CreateNewNode();
			n.Set(nullptr, this->own_turn.tile, out, false);
			n.cost = this->own_turn.cost;
			this->AddStartupNode(n);
		}
		if (this->origin_turn.in == INVALID_TRACKDIR) return;
		Node &n = this->CreateNewNode();
		n.Set(nullptr, this->origin_tile, this->origin_turn.back, true);
		n.turn_in = this->origin_turn.in;
		n.cost = this->AtRoadSpeed(PeepVanTurnCost(), RoadLimit(this->GetVehicle(), this->origin_tile));
		this->AddStartupNode(n);
	}
};

struct CYapfRoad : CYapfRoadCommon<CYapfRoad_TypesT<CYapfRoad, CYapfDestinationTileRoadT>> {};

struct CYapfRoadTwoWay : CYapfRoadCommon<CYapfRoad_TypesT<CYapfRoadTwoWay, CYapfDestinationTileRoadT, CYapfOriginTileTwoWayT>> {};

struct CYapfRoadAnyDepot : CYapfRoadCommon<CYapfRoad_TypesT<CYapfRoadAnyDepot, CYapfDestinationAnyDepotRoadT>> {};

struct CYapfRoadAnyDepotTwoWay : CYapfRoadCommon<CYapfRoad_TypesT<CYapfRoadAnyDepotTwoWay, CYapfDestinationAnyDepotRoadT, CYapfOriginTileTwoWayT>> {};

Trackdir YapfRoadVehicleChooseTrack(const RoadVehicle *v, TileIndex tile, DiagDirection enterdir, TrackdirBits trackdirs, bool &path_found, RoadVehPathCache &path_cache)
{
	Trackdir td_ret = CYapfRoad::stChooseRoadTrack(v, tile, enterdir, path_found, path_cache);

	return (td_ret != INVALID_TRACKDIR) ? td_ret : (Trackdir)FindFirstBit(trackdirs);
}

bool YapfRoadVehicleCheckReverse(const RoadVehicle *v, int turn_time, int turn_detour)
{
	return CYapfRoadTwoWay::stCheckReverse(v, v->tile, v->GetVehicleTrackdir(), turn_time, turn_detour);
}

FindDepotData YapfRoadVehicleFindNearestDepot(const RoadVehicle *v, int max_distance)
{
	TileIndex tile = v->tile;
	Trackdir trackdir = v->GetVehicleTrackdir();

	if (!HasTrackdir(GetTrackdirBitsForRoad(tile, GetRoadTramType(v->roadtype)), trackdir)) {
		return FindDepotData();
	}

	return CYapfRoadAnyDepot::stFindNearestDepot(v, tile, trackdir, max_distance);
}

FindDepotData YapfRoadVehicleFindNearestDepotTwoWay(const RoadVehicle *v, int reverse_cost)
{
	const Trackdir trackdir = v->GetVehicleTrackdir();
	if (!HasTrackdir(GetTrackdirBitsForRoad(v->tile, GetRoadTramType(v->roadtype)), trackdir)) return FindDepotData();

	return CYapfRoadAnyDepotTwoWay::stFindNearestDepotTwoWay(v, v->tile, trackdir, reverse_cost);
}
