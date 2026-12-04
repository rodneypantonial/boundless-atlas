// Live rebase P3, Rd (docs/022 §8.8.12, docs/038 §1.4 R-4): a bounded walk of the managed heap from roots, for every
// script-held position the P2 walk (Vector3 fields of live GameObjects) could not see: interactions, situations,
// closures, collections, structs and statics. No game type is named here (positions are found by type name), so the
// offline self-check (tools/selftest/rebasewalk) runs it on fake types.
//
// Roots: the objects the caller passes (live GameObjects), then the statics of the types it passes. A static of a type
// with a type initializer (§8.8.45): skipped when its declared type cannot reach a position (CanReach, metadata only);
// else the native init bit (Init) decides: ran = read as any static, not run = still its zero default, nothing to shift
// (counted uninitialized, watched until the slide); no reader or an unknown state = unread, keeps one-way slides refused. From a root the walk follows every reference field, array element, delegate target and boxed value;
// structs are walked in place (up to 4 deep) and written back through their container. Visited objects are kept by
// reference identity. Bound: MaxObjects (a walk that hits it is truncated and refuses a slide).
//
// A hit is a Sims3.SimIFace.Vector3 (x, z) or the pos row of a Sims3.SimIFace.Matrix44 whose x, z lie in the window.
// Its key is the declaring type and field ("Ns.Type.field"); a hit inside a System collection carries the key of the
// field that holds the collection plus "[]". Each key has a kind from the classification table:
//   shift   a world position: moved by the step after the native passes (exact by the binade rule, else refused)
//   leave   not a world position (an offset, a UI point, a sentinel): left as it is
//   derived recomputed from the native side after the slide by the caller (a cached inverse transform): left here
//   rekey   a position used as a key of a dictionary or hash set (G-689): the collection is re-keyed in the slide tick
//           (every entry taken out in enumeration order, its in-window key shifted, put back in the same order)
//   refuse  a position the walk cannot move correctly (a key of a collection that is not an IDictionary or HashSet): refuses
// A shift row may carry "unless <field>": a hit whose holder has that sibling field set (not its default value) is a
// relative value (an effect parented to a slot) and is left, under its own row "<key> (<field> set)".
// "shift <key> if <field>" is the inverse: shifted only while the holder's tag field is set; a hit whose tag is its
// default (GameObjectHitType.None, ScenePickObjectType.None: no hit, no pick) is an unset value and goes to the leave
// row "<key> (<field> unset)". "shift <key> zero-unset": a hit whose x, y and z are all +0 bit for bit is EA's
// never-written default (Vector3.Empty) and goes to the leave row "<key> (zero, unset)": not a world position, so it is
// never counted in the dropped column and never moved. Without a row option (0, 0, 0) is a world position as any other.
// Fixed holders (the caller's world lot: corners, position and entry point from the terrain extents) are left under
// "<key> (world frame)". Family rule: a key not in the table whose field name ends in a direction, colour or rotation
// word (Fwd, Forward, Direction(s), Dir, Normal, Color, Rotation, Offset(s), or the name Up) is leave; the row carries
// Family. Constant rule (before the family rule): a static readonly field read directly is leave, family "constant".
// A key not in the table is unclassified and refuses a one-way slide; once classified it no longer blocks. A position
// used as a dictionary or set key is always rekey (moving it in place would break the hash), whatever the table says. Household scope: a root the caller
// marks household (household, selected or unknown-scope Sim) and every static root count as household; a shift hit
// whose value lies in the dropped column refuses the slide whatever its owner (it would leave the window).
//
// Modes: 0 count only (the dry run: nothing written; with Record the shift hits are kept for Validate / Apply, the
// one-way path), 2 round trip (every non-leave, non-refuse hit moved by the step and back at once, compared bit for bit,
// restored on a mismatch, so the world is whole at every yield).
//
// Slices: with BudgetMs >= 0 and a Yield callback the walk yields whenever a slice has run BudgetMs (clock NowUs); the
// queue and the visited set are the resumable cursor. Past MaxTotalMs the walk stops as truncated (it must finish
// under the gate's fade). The heap can change between slices: a one-way slide uses the recorded shift hits only after
// Validate (every recorded holder still reads its recorded value) in the same tick as the slide, and the caller
// restarts the census when Validate or its root check fails.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;

namespace Atlas
{
    public sealed class RebaseWalk
    {
        public enum Kind { Unclassified, Shift, Leave, Refuse, Derived, Rekey }
        public delegate bool Scope(object root);   // true: household, selected or unknown scope
        public delegate void Tick();               // a slice ended: lets the caller yield
        // where a value lives: a field of H (H null: a static), element I of array H (F null), or field F of the struct at P
        // (a struct inside a struct, written back through it). Built only for hits: no allocation per walked field.
        sealed class LocBox { public Loc L; }
        struct Loc { public object H; public FieldInfo F; public int I; public LocBox P; }
        sealed class Rec { public Loc L; public float X, Z; public bool Pk, Hh; public object Root; public object Box, P; public FieldInfo PosF, Fx, Fz; }   // Box..Fz: read by Refresh for Apply in the same tick
        // per type: the walked fields, their keys and whether a collection field name says "key"
        sealed class TypeInfo { public FieldInfo[] F; public string[] Key; public bool[] KeyName; public bool Inner; public bool[] Reach; }

        public sealed class Row { public string Key; public Kind Kind; public int Hits, Dropped, Inexact, Household, Parked; public float X, Z; public string Family; }

        // Every key the live census showed (SV 12-04, two jobs, docs/022 §8.8.28) plus same-pattern siblings read in the
        // decompile (Steam 1.67 scripts). [verified] = meaning read in the decompile: writers and readers of the field.
        public static readonly string[] kTable = {
            "shift Sims3.Gameplay.Objects.Vehicles.CarNpcManager.mTargetMatrix",                  // V-038-5: pos row applied to a car [verified]
            "shift Sims3.Gameplay.Interactions.InteractionInstance.mSavedTargetPosition",        // target position, lot lookup [verified]
            "derived Sims3.Gameplay.Core.Lot.mWorldToLotTransform",                              // World.LotGetWorldToLotTransform(lot id), refetched [verified]
            "shift Sims3.Gameplay.Core.Lot.mPosition",                                           // corner average, Position [verified]
            "shift Sims3.Gameplay.Core.Lot.mLotEntryPnts[]",                                     // edge midpoints toward the road [verified]
            "shift Sims3.Gameplay.Core.Lot.mBestRouteIntoLotLocation",                           // route target into the lot [verified]
            "shift Sims3.Gameplay.Core.Corners.mPoints[]",                                       // built from LotCorners / Rect / world points only [verified]
            "shift Sims3.Gameplay.Core.DynamicRegionBase.mFootprintPosition",                    // region centroid, footprint SetPosition [verified]
            "shift Sims3.Gameplay.Objects.Vehicles.StreetParking+ParkingSpot.Position",          // spot position, car matrix pos row [verified]
            "shift Sims3.Gameplay.Objects.Vehicles.CarOwnable.mGetInChirpSoundPosition",         // car position, Audio.StartSound [verified]
            "shift Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyPosition",                 // compared with Position after build-buy [verified]
            "shift Sims3.Gameplay.Objects.Seating.ChairSectional.mBuildBuyPosition",             // same pattern as Cabinetry [verified]
            "shift Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentPos",          // Position or actor position + offset, SetPosition [verified]
            "shift Sims3.Gameplay.ActorSystems.PetManager.FavoriteSleepingSpotPosition",         // compared with object Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mOuterRouteVerts[][]",                   // skate lane points from Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mInnerRouteVerts[][]",                   // [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mCornerVectors[]",                       // rink bounds from Position [verified]
            "shift Sims3.Gameplay.Pools.SkatableTerrain.mShorelinePoints[]",                     // world shoreline points [inferred: name, same class]
            "shift Sims3.Gameplay.Objects.SkatingRink.mOuterRouteVerts[][]",                     // CreateRinkBounds(Position) / lanes [verified]
            "shift Sims3.Gameplay.Objects.SkatingRink.mInnerRouteVerts[][]",                     // [verified]
            "shift Sims3.Gameplay.Objects.SkatingRink.mCornerVectors[]",                         // [verified]
            "shift ScriptCore.VisualEffect.mPos unless mParentId",                               // world position, or slot offset when parented [verified]
            "leave ScriptCore.VisualEffect.mTargetPos",                                          // offset from the target slot or bone [verified]
            "leave ScriptCore.VisualEffect.mFwd",                                                // direction [verified]
            "leave ScriptCore.VisualEffect.mUp",                                                 // direction [verified]
            "leave Sims3.SimIFace.Quaternion.v",                                                 // rotation vector part [verified]
            "leave Sims3.Gameplay.Objects.Counters.Cabinetry.mBuildBuyForward",                  // ForwardVector [verified]
            "leave Sims3.Gameplay.Objects.Counters.Cabinetry.mNewForward",                       // SetForward argument [verified]
            "leave Sims3.Gameplay.Objects.Environment.SwingSet.mBuildBuyForward",                // ForwardVector [verified]
            "leave Sims3.Gameplay.Objects.HobbiesSkills.BandInstrument.mInstrumentFwd",          // ForwardVector [verified]
            "leave Sims3.Gameplay.CAS.CASFairyData.mWingColor",                                  // an RGB colour [verified]
            "leave Sims3.Gameplay.ThoughtBalloons.ThoughtBalloonManager+BalloonData.mOffset",    // added to a slot position [verified]
            // AtlasPondSet 12-04 (docs/022 §8.8.41): 7 more live keys plus same-code siblings
            "derived Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicFootprintVertices[]",         // scratch: rewritten from PositionOnFloor right before its only reader, Route.AddDiscourageFootprint (native copy moves natively) [verified]
            "derived Sims3.Gameplay.Core.DynamicSimFootprint.mDynamicTurnHelperFootprintVertices[]", // same, for Route.AddPrivateFootprint (large animals, boats) [verified]
            "shift Sims3.Gameplay.Objects.Environment.Sprinkler.mDiscourageFootprintPoints[]",      // built once, read later by SetPuddles: a world polygon [verified]
            "shift Sims3.UI.ScenePickArgs.mWorldPos if mObjectType",                              // last mouse pick, read by PickObjectTask / hover; None = no pick [verified]
            "shift Sims3.UI.ScenePickArgs.mDisplayPos if mObjectType",                            // camera lerp target of the pick [verified]
            "shift Sims3.SimIFace.GameObjectHit.mPoint if mType",                                 // held by queued interactions (GoHere targets); None = no hit [verified]
            "shift Sims3.Gameplay.Careers.CareerSelectionModel.mPrevPosition zero-unset",         // camera target to restore (CameraController.GetTarget) [verified]; zero = never written [inferred]
            "shift Sims3.UI.MapTagPickerDialog.mPrevPosition zero-unset",                         // same pattern [verified writer]
            "shift Sims3.UI.Hud.OpportunityDialog.mPrevPosition zero-unset",                      // same pattern [verified writer]
            "leave Sims3.Gameplay.Objects.SnowWaterFight+PlayWith+Definition.mHitPosition",       // scratch: set from the pick at the top of Test, read in the same Test [verified]
            // known-cases rerun2 12-04 (objects-park, forcefallback-sv; docs/022 §8.8.51): EA and NRaas keys [verified: writers and readers read]
            "shift NRaas.OverwatchSpace.Alarms.StuckCheck+StuckSimData.mLastPosition",            // compared with the Sim's Position; default Invalid
            "shift ScriptCore.Route.mOriginalStartPoint zero-unset",                              // GetOriginalStartPoint; zero before the first plan
            "shift ScriptCore.Route.mCurrentStartPoint zero-unset",                               // set on Replan, GetCurrentStartPoint
            "shift ScriptCore.Route.mPlanStartPoint zero-unset",                                  // GetPlanStartPoint
            "shift ScriptCore.Route.mDestinationPoint zero-unset",                                // GetApproximateOriginalDestination, compared on AddDestination
            "shift Sims3.SimIFace.RoutePlanResult.mDestination zero-unset",                       // read by gameplay (GetLotAtPoint), AboutToPlanCallback
            "shift Sims3.SimIFace.RoutePlanResult.mBlockerLocation zero-unset",                   // door Position; zero = no blocker (IsSimilarTo(Zero))
            "shift Sims3.Gameplay.ActorSystems.BuffFrozenSolid+BuffInstancFrozenSolid.mResetPos zero-unset", // Teleport target on thaw
            "leave Sims3.Gameplay.ActorSystems.MoodManager.kColorForWorstMood",                   // RGB
            "leave Sims3.Gameplay.CAS.CASLogic.mPosition",                                        // constant CAS room point, camera offset
            "shift Sims3.Gameplay.Core.Camera+PersistedData.mPosition",                           // saved camera, restored by RestorePersistedState
            "shift Sims3.Gameplay.Core.Camera+PersistedData.mTarget",                             // same
            "shift Sims3.Gameplay.Core.Camera.mLastCutawayFocusPos zero-unset",                   // actor Position, SetWallCutawayFocusPos
            "shift Sims3.Gameplay.Core.Camera.mPreviousPosition",                                 // change detector vs the camera; default Invalid
            "shift Sims3.Gameplay.Core.Camera.mPreviousTarget",                                   // same
            "leave Sims3.Gameplay.Core.LotManager+RunStuckCheckHelper.kDirections[]",             // unit directions
            "leave Sims3.Gameplay.Core.PlumbBob+SlotOffset.Offset",                               // constant slot offsets
            "shift Sims3.Gameplay.Core.SocialGroupDiscourageRegion.mPoints[] zero-unset",         // member positions; zero = spare backing slots [inferred]
            "shift Sims3.Gameplay.Interactions.TerrainInteraction.Destination",                   // Hit.mPoint, GetLotAtPoint; default Invalid
            "leave Sims3.Gameplay.ObjectComponents.PetSurfaceData.mContainmentOffset",            // containment offset
            "leave Sims3.Gameplay.Objects.Entertainment.PhotoBooth.kBackdropOffsets[]",           // static readonly offsets
            "shift Sims3.Gameplay.Objects.Jetpack.mJigStartLocation zero-unset",                  // static, compared with Actor.Position
            "leave Sims3.Gameplay.Objects.Vehicles.BikeRack.kScooterOffset",                      // AttachToSlot offset
            "shift Sims3.Gameplay.Routing.PortalAction.mPortalStartPos",                          // passed to LockRoutingLane later
            "shift Sims3.Gameplay.Routing.RouteContext.mPrevDestObjPosition",                     // dest object Position; default Invalid
            "leave Sims3.Gameplay.Situations.PromSituation.kBackdropOffsets[]",                   // static readonly offsets
            "shift Sims3.Gameplay.Tutorial.IntroTutorial.mCouchStartPos zero-unset",              // static, default Empty, compared with the couch
            "leave Sims3.SimIFace.Simulator+ObjectInitParameters.mCreateFacing",                  // facing direction
            "leave Sims3.Store.Objects.TreeOfProsperity.kFreshFruitFXOffsetTree",                 // ParentTo slot offset
            // Vector3.Zero/Empty/Origin/UnitX/UnitY/UnitZ: the static initonly rule (Hit)
            // our own script state (s3 mods/ts3fixes, mods/ts3agent; every Vector3 field of both, read 12-04): world positions
            // shift, (0, 0, 0) = never written; lot records dropped by their own lot-moved check (they also hold world-cell
            // keys the walk cannot see) are left
            "shift Ts3Fixes.Fixes.sCamPos zero-unset", "shift Ts3Fixes.Fixes.sCamTarget zero-unset", "shift Ts3Fixes.Fixes.sViewers[] zero-unset",
            "shift Ts3Fixes.Fixes.sDartPos zero-unset", "shift Ts3Fixes.Fixes.sUsePos zero-unset", "shift Ts3Fixes.Fixes.sOwnPosA zero-unset",
            "shift Ts3Fixes.Fixes.sOwnPosB zero-unset", "shift Ts3Fixes.Fixes.sCePos zero-unset", "shift Ts3Fixes.Fixes+BcRes.At zero-unset",
            "shift Ts3Fixes.Fixes+EnvRes.At zero-unset", "shift Ts3Fixes.Fixes+LotReq.Target zero-unset", "shift Ts3Fixes.Fixes+LotReq.HbPos[] zero-unset",
            "shift Ts3Fixes.Fixes+HcBoat.From zero-unset", "shift Ts3Fixes.Fixes+RlCall.From zero-unset", "shift Ts3Fixes.Fixes+UfFill.Goal zero-unset",
            "shift Ts3Fixes.Fixes+UfFill.Start zero-unset", "shift Ts3Fixes.Fixes+NseTrack.Pos zero-unset", "shift Ts3Fixes.Fixes+StuckWatchdog+Seen.Pos zero-unset",
            "shift Ts3Fixes.Fixes+StuckWatchdog+Still.Pos zero-unset", "shift Ts3Fixes.Fixes+SflUse.LaneA zero-unset", "shift Ts3Fixes.Fixes+SflUse.LaneB zero-unset",
            "shift Ts3Fixes.Fixes+StuckWatchdog+Reset.Pos zero-unset", "shift Ts3Fixes.Fixes+RouteFails.Pos zero-unset", "shift Ts3Fixes.Fixes+CtDrive.End zero-unset",
            "shift Ts3Fixes.Fixes+CtDrive.RouteEnd zero-unset", "shift Ts3Fixes.Fixes+Request.BakeSales[] zero-unset", "shift Ts3Fixes.Fixes+BuCase.Origin zero-unset",
            "shift Ts3Fixes.Fixes+BuCase.Goal zero-unset", "shift Ts3Fixes.Fixes+BuExit.Origin zero-unset", "shift Ts3Fixes.Fixes+BuExit.Slot zero-unset",
            "shift Ts3Fixes.Fixes+BuSlots.Pos[] zero-unset", "shift Ts3Fixes.Fixes+BtmEntry.Start zero-unset", "shift Ts3Fixes.Fixes+CpItem.Pos zero-unset",
            "shift Ts3Fixes.Fixes+CpRecord.CamPos zero-unset", "shift Ts3Fixes.Fixes+CpRecord.CamTarget zero-unset", "shift Ts3Fixes.Fixes+CvSample.pos zero-unset",
            "shift Ts3Fixes.Fixes+EskArm.Pos zero-unset", "shift Ts3Fixes.Fixes.sEvrSpots[] zero-unset", "shift Ts3Fixes.Fixes+FsObj.Slot zero-unset",
            "shift Ts3Fixes.Fixes.sFsViewers[] zero-unset", "shift Ts3Fixes.Fixes+LevelLink.A zero-unset", "shift Ts3Fixes.Fixes+LevelLink.Z zero-unset",
            "shift Ts3Fixes.Fixes.sPrxEnds[] zero-unset", "shift Ts3Fixes.Fixes+RuCase.Goal zero-unset", "shift Ts3Fixes.Fixes.sRfpPos[] zero-unset",
            "shift Ts3Fixes.Fixes+FailEntry.Start zero-unset", "shift Ts3Fixes.Fixes+RflCmd.Goal zero-unset", "shift Ts3Fixes.Fixes+RouteSrcCall.Goal zero-unset",
            "shift Ts3Fixes.Fixes.sBmSpot[] zero-unset", "shift Ts3Fixes.Fixes+UfGhostLine.P[] zero-unset", "shift Ts3Fixes.Fixes+UfFinishRec.End zero-unset",
            "shift Ts3Fixes.Fixes+UfSiteSeen.Pos zero-unset", "shift Ts3Fixes.Fixes.sUfSiteCam zero-unset", "shift Ts3Fixes.Fixes+UfTpPlace.At zero-unset",
            "shift Ts3Fixes.Fixes+UnRec.Spot zero-unset", "shift Ts3Fixes.Fixes+UnCase.From zero-unset", "shift Ts3Fixes.Fixes+VlCase.Goal zero-unset",
            "shift Ts3Fixes.Fixes+VlCase.Eye zero-unset", "shift Ts3Fixes.Fixes+WhsCase.Goal zero-unset",
            "leave Ts3Fixes.Fixes+SpotVerdicts.LotPos", "leave Ts3Fixes.Fixes+SpotVerdicts.NoSpotNear", "leave Ts3Fixes.Fixes+SpotVerdicts.Good[]",
            "leave Ts3Fixes.Fixes+SpotVerdicts.Fwds[]", "leave Ts3Fixes.Fixes+SemLot.LotPos", "leave Ts3Fixes.Fixes+SemLot.Corner0", "leave Ts3Fixes.Fixes+SemLot.Corner2",
            "leave Ts3Fixes.Fixes+UfLotGeo.m0", "leave Ts3Fixes.Fixes+UfLotGeo.m1", "leave Ts3Fixes.Fixes+UfLotGeo.m2", "leave Ts3Fixes.Fixes+UfLotGeo.m3", "leave Ts3Fixes.Fixes+UfLotGeo.C",
            "shift Ts3Agent.Handlers.sCalibCamPos zero-unset", "shift Ts3Agent.Handlers.sCalibCamTarget zero-unset", "shift Ts3Agent.Handlers.sSwSpot zero-unset",
            "shift Ts3Agent.Handlers.sSwBinOn zero-unset", "shift Ts3Agent.Handlers.sSwBinOff zero-unset", "shift Ts3Agent.Handlers.sHbStart zero-unset",
            "shift Ts3Agent.Handlers.sIswSpot zero-unset", "shift Ts3Agent.Handlers.sPrSpot zero-unset", "shift Ts3Agent.Handlers.sPrLastPos zero-unset",
            "shift Ts3Agent.Handlers.sScSamPark zero-unset", "shift Ts3Agent.Handlers.sScNpcHome zero-unset", "shift Ts3Agent.Handlers.sSrGoal zero-unset",
            "shift Ts3Agent.Handlers.sStrandSpot[] zero-unset", "shift Ts3Agent.Handlers.sCvPos[] zero-unset", "shift Ts3Agent.Handlers.sUnroutable[] zero-unset",
            "shift Ts3Agent.Handlers.sStormNoPath[] zero-unset", "shift Ts3Agent.Handlers+BgsSim.Sea zero-unset", "shift Ts3Agent.Handlers+BgsSim.Shore zero-unset",
            "shift Ts3Agent.Handlers+BnpSim.Dest zero-unset", "shift Ts3Agent.Handlers+Bld.c00 zero-unset", "shift Ts3Agent.Handlers+BldPlaced.p zero-unset",
            "shift Ts3Agent.Handlers+HlrSim.Spot zero-unset", "shift Ts3Agent.Handlers+HlrSim.Gangway zero-unset", "shift Ts3Agent.Handlers+HlrSim.GetOut zero-unset",
            "shift Ts3Agent.Handlers+Lay.c00 zero-unset", "shift Ts3Agent.Handlers+Lay.camPos zero-unset", "shift Ts3Agent.Handlers+Lay.camTarget zero-unset",
            "shift Ts3Agent.Handlers+ShTrack.Pos zero-unset", "shift Ts3Agent.Handlers+WcSim.supHist[] zero-unset",
            "leave Ts3Agent.Handlers+Bld.ex", "leave Ts3Agent.Handlers+Bld.ez", "leave Ts3Agent.Handlers+Lay.ex", "leave Ts3Agent.Handlers+Lay.ez",   // tile axis offsets
        };
        readonly Dictionary<string, string> mUnless = new Dictionary<string, string>(), mIf = new Dictionary<string, string>();
        readonly Dictionary<string, bool> mZero = new Dictionary<string, bool>();
        // holders whose positions stay in the terrain frame (the world lot's): value null = every field, else that field only
        public readonly Dictionary<object, string> Fixed = new Dictionary<object, string>(new RefEq());

        sealed class RefEq : IEqualityComparer<object>
        {
            public new bool Equals(object a, object b) { return ReferenceEquals(a, b); }
            public int GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }
        // §8.8.54 the visited set: identity keys, open addressing with linear probing on two arrays (odd size, load <= 3/4)
        internal sealed class SeenMap
        {
            object[] mK, mV; int mN;
            public SeenMap(int hint) { int c = hint + hint / 8; c = c + c / 3; Alloc(c < 64 ? 64 : c); }
            void Alloc(int c) { c |= 1; mK = new object[c]; mV = new object[c]; }
            public int Count { get { return mN; } }
            public int Capacity { get { return mK.Length; } }
            int Find(object o)
            {
                int i = (int)(((uint)RuntimeHelpers.GetHashCode(o) * 2654435761u) % (uint)mK.Length);
                while (mK[i] != null && !ReferenceEquals(mK[i], o)) if (++i == mK.Length) i = 0;
                return i;
            }
            public bool ContainsKey(object o) { return mK[Find(o)] != null; }
            public bool TryGetValue(object o, out object v) { int i = Find(o); v = mV[i]; return mK[i] != null; }
            public object this[object o]
            {
                set
                {
                    int i = Find(o);
                    if (mK[i] == null) { mK[i] = o; mN++; }
                    mV[i] = value;
                    if (mN * 4L > mK.Length * 3L) Grow();
                }
            }
            void Grow()   // only past the largest earlier walk (the hint)
            {
                object[] k = mK, v = mV;
                Alloc(k.Length * 2);
                for (int j = 0; j < k.Length; j++) if (k[j] != null) { int i = Find(k[j]); mK[i] = k[j]; mV[i] = v[j]; }
            }
        }
        struct Work { public object O, Root, Coll; public string Label; public bool Hh, Keyed, Pk; public int Depth; }   // Root: the census root (an object or a static's Type) it was first reached from (§8.8.48); Coll: G-689

        // settings
        public float X0, X1, Z0, Z1;
        public int Dx, Dz, Mode, MaxObjects = 2000000, MaxDepth = int.MaxValue;
        public int BudgetMs = -1, MaxTotalMs = 20000;   // BudgetMs < 0: one slice; 0: yield after every object (self-check)
        public long BudgetUs = -1;                       // >= 0 (with BudgetMs >= 0): the slice budget in microseconds (§8.8.47 RdIdle)
        public bool Record;                              // mode 0: keep the shift hits for Validate / Apply
        public Tick Yield;
        public delegate long Clock();                    // microseconds
        public Clock NowUs;                              // null: Environment.TickCount (10-16 ms steps); the game passes EA's StopWatch
        public readonly Dictionary<string, Kind> Table = new Dictionary<string, Kind>();
        // §8.8.45 statics behind a type initializer: the native StaticInit (rebase 19+). op 0: has f's class run its type
        // initializer (1 ran, 0 not run, -1 unknown), never running it; 1 clear the watch; 2 watch f's class (index, < 0
        // failed); 3 first watched index >= i whose state is no longer "not run" (-1 none, < -1 unreadable). Null: no reader, every static
        // behind an initializer that can reach a position counts unread (refuses), as before.
        public delegate int InitOp(int op, FieldInfo f, int i);
        public InitOp Init;
        // results
        public int Objects, Roots, StaticTypes, StaticFields, UnreadTypes, UnreadFields, Fields, InWindow, Moved, Skipped, Mismatches, Errors, DepthCut;
        public int SkippedStatics, UninitFields, UninitTypes, LateInits;   // §8.8.45: skipped by type, initializer not run, read after the census
        int mDepth = -1;   // depth of the object being visited; roots and statics are pushed at depth 0
        // §8.8.31 / §8.8.37: true for a root this slide parks (a non-household Sim or a world-lot object in the dropped
        // column, parked right before the native slide). Its dropped-column hits are counted as Parked, not Dropped: they
        // do not refuse the slide and its shift holders move with the native side (which moves the parked object too).
        public Scope Parking;
        bool mPk;
        object mRoot;   // the root of the work being visited (§8.8.48 RdLazy)
        object mColl;   // the dictionary or hash set whose inner arrays are being walked (G-689), else null
        // Registry (docs/022 §8.8.29, [Rebase] RdRegistry): Prune skips every field and array whose declared type cannot
        // lead to a position by type metadata (CanReach); the registry walk also skips such roots and static types
        public bool Prune;
        public bool Truncated;
        public readonly Dictionary<string, Row> Rows = new Dictionary<string, Row>();
        public int Ms, Slices = 1, MaxSliceMs;
        public int Recorded { get { return mRec.Count; } }
        readonly List<Rec> mRec = new List<Rec>();
        long mSlice0, mTotal0;   // slice and walk start, microseconds
        long Now() { return NowUs != null ? NowUs() : Environment.TickCount * 1000L; }
        int SliceMs() { return (int)((Now() - mSlice0) / 1000); }
        int TotalMs() { return (int)((Now() - mTotal0) / 1000); }

        static readonly Dictionary<Type, TypeInfo> sFields = new Dictionary<Type, TypeInfo>();
        public static void Forget() { sFields.Clear(); sF.Clear(); sSet.Clear(); }
        public static int CachedTypes { get { return sFields.Count; } }

        // §8.8.54 (12-04, R1 p2 FAIL): EA's Dictionary allocates one Slot object per entry (1.5M per SV walk) and rehashes
        // its whole chain table on every growth; both run inside a slice (the GC pauses and rehash between clock reads were
        // the 0.8-2.8 s slices, growing walk by walk until the fourth walk passed MaxTotalMs). The visited set is two
        // arrays sized from the largest walk so far, the queue too: no per-object allocation, no growth after the first walk.
        static int sSeenHint = 1024, sQueueHint = 1024;
        readonly SeenMap mSeen = new SeenMap(sSeenHint);   // object -> the root it was first reached from
        readonly Queue<Work> mQ = new Queue<Work>(sQueueHint);
        public int SeenCapacity { get { return mSeen.Capacity; } }
        int mGc0;   // GC.CollectionCount(0) at the slice start (the "Rd gc" line)
        public int Gcs, GcSlices, MaxSliceNoGcMs;   // collections during the walk, slices that held one, worst slice without one
        int mTick;   // objects since the last clock read

        public RebaseWalk()
        {
            foreach (string s in kTable) AddRow(s);
        }

        // one table row: "<kind> <key>", "shift <key> unless <field>", "shift <key> if <field>" or "shift <key> zero-unset"
        public void AddRow(string s)
        {
            int sp = s.IndexOf(' ');
            string k = s.Substring(0, sp), key = s.Substring(sp + 1);
            int u = key.IndexOf(" unless "), f = key.IndexOf(" if ");
            if (u > 0) { string g = key.Substring(u + 8); key = key.Substring(0, u); mUnless[key] = g; Table[key + " (" + g + " set)"] = Kind.Leave; }
            else if (f > 0) { string g = key.Substring(f + 4); key = key.Substring(0, f); mIf[key] = g; Table[key + " (" + g + " unset)"] = Kind.Leave; }
            else if (key.EndsWith(" zero-unset")) { key = key.Substring(0, key.Length - 11); mZero[key] = true; Table[key + " (zero, unset)"] = Kind.Leave; }
            Table[key] = k == "shift" ? Kind.Shift : k == "leave" ? Kind.Leave : k == "derived" ? Kind.Derived : Kind.Refuse;
        }

        public static bool IsPos(Type t) { return t != null && (t.FullName == "Sims3.SimIFace.Vector3" || t.FullName == "Sims3.SimIFace.Matrix44"); }
        static bool Inner(Type t) { string n = t.Namespace; return n != null && (n == "System" || n.StartsWith("System.")); }

        // one root alone (§8.8.31 restore of a parked object): the objects in skip are never entered, so other live objects
        // keep their own frame. Call before Run.
        public void Skip(IEnumerable<object> skip) { foreach (object o in skip) if (o != null) mSeen[o] = null; }

        public void Run(IEnumerable<object> roots, Scope scope, IEnumerable<Type> staticTypes)
        {
            mTotal0 = mSlice0 = Now();
            int gc = mGc0 = GC.CollectionCount(0);
            // §8.8.48 Lazy: household-scope roots first, drained before the rest, so every object they reach is attributed to
            // a household root (first sight wins); off: one pass in the caller's order (today's census)
            for (int pass = Lazy ? 0 : 1; pass < 2; pass++)
            {
                foreach (object r in roots)
                {
                    if (r == null) continue;
                    bool hh = true;
                    try { hh = scope == null || scope(r); } catch (Exception) { hh = true; }
                    if (Lazy && (pass == 0) != hh) { if (pass == 0) mFarRoot[r] = true; continue; }
                    Roots++;
                    try { mPk = Parking != null && Parking(r); } catch (Exception) { mPk = false; }   // unknown: counts as dropped
                    if (KeepRoots) mRoots[r] = true;
                    mRoot = r; Push(r, null, hh, false);
                    mPk = false; mRoot = null;
                }
                Drain();
                // §8.8.49 Lazy: statics walk between the household and the far roots, so what a static holds belongs to the
                // static (NOW, shifted in the slide tick), never to a far root; the static walk stops at far roots
                if (Lazy && pass == 0) RunStatics(staticTypes);
            }
            if (!Lazy) RunStatics(staticTypes);
            Snap(Mode == 2);
            int last = SliceMs(); if (last > MaxSliceMs) MaxSliceMs = last;
            if (GC.CollectionCount(0) != mGc0) GcSlices++; else if (last > MaxSliceNoGcMs) MaxSliceNoGcMs = last;
            Gcs = GC.CollectionCount(0) - gc;
            Ms = TotalMs();
        }

        void RunStatics(IEnumerable<Type> staticTypes)
        {
            if (staticTypes != null) foreach (Type t in staticTypes) { if (!Slice()) break; mRoot = t; bool read = Statics(t); mRoot = null; if (read && StaticSpanOf != null) IndexStatic(t); Drain(); }
        }

        void Push(object o, string label, bool hh, bool keyed)
        {
            if (o == null || o is string || o is MemberInfo || o is Assembly || o is Module || o is RebaseWalk) return;
            if (o.GetType().IsValueType) return;   // boxed values are handled where they are found
            if (Leaf(o)) { Leaves++; return; }
            if (Lazy && mRoot is Type)
            {
                // §8.8.49: a static's delegate (alarm, event listener, callback list) runs code on its target outside the
                // target's own task: a far root it calls back is NOW
                Delegate dg = o as Delegate;
                if (dg != null) { try { foreach (Delegate x in dg.GetInvocationList()) if (x.Target != null && mFarRoot.ContainsKey(x.Target)) mCbRoot[x.Target] = true; } catch (Exception) { } }
                if (mFarRoot.ContainsKey(o) && !mSeen.ContainsKey(o)) return;   // a far root: its own pass attributes it, its gates guard it
            }
            object seenBy;
            if (mSeen.TryGetValue(o, out seenBy)) { if (Lazy && !(o is Array && ((Array)o).Length == 0)) Edge(mRoot, seenBy); return; }   // a shared empty array (List<T>'s) holds nothing: no edge
            if (mDepth + 1 > MaxDepth) { DepthCut++; return; }
            if (mSeen.Count >= MaxObjects) { Truncated = true; return; }
            mSeen[o] = mRoot;
            if (mSeen.Count > sSeenHint) sSeenHint = mSeen.Count;
            Work w; w.O = o; w.Root = mRoot; w.Label = label; w.Hh = hh; w.Keyed = keyed; w.Pk = mPk; w.Coll = mColl; w.Depth = mDepth + 1;
            mQ.Enqueue(w);
            if (mQ.Count > sQueueHint) sQueueHint = mQ.Count;
        }

        // Rd leaves (§8.8.51): a leaf has nothing the walk follows (an array of primitives, enums or strings, or an object
        // whose instance fields are all primitive, enum, pointer or string; FieldsOf drops those), so Visit would read
        // nothing from it. It is never queued nor kept in the visited set: same rows, record and order, fewer objects.
        // NoLeafSkip: the self-check's reference walk.
        public bool NoLeafSkip;
        public int Leaves;   // leaf references not entered (counted per reference, not per object)
        bool Leaf(object o)
        {
            if (NoLeafSkip || o is Delegate) return false;
            Array a = o as Array;
            if (a != null) { Type et = a.GetType().GetElementType(); return et.IsPrimitive || et.IsEnum || et == typeof(string); }
            return FieldsOf(o.GetType()).F.Length == 0;
        }

        // ends the slice when it has run its budget: yield, then false when the walk is past MaxTotalMs (truncated)
        bool Slice()
        {
            if (Yield == null || BudgetMs < 0) return true;
            if (BudgetMs > 0 && (++mTick & 63) != 0) return true;   // the game's clock is an internal call: read it every 64 objects
            return Pause();
        }
        // the clock part of Slice: also called every 256 array elements (§8.8.39: one big array was a 437 ms slice on SV)
        bool Pause()
        {
            if (Yield == null || BudgetMs < 0) return true;
            if (Truncated && TotalMs() > MaxTotalMs) return false;
            int ms = SliceMs();
            if (BudgetUs >= 0 ? Now() - mSlice0 < BudgetUs : ms < BudgetMs) return true;
            if (ms > MaxSliceMs) MaxSliceMs = ms;
            int g = GC.CollectionCount(0);
            if (g != mGc0) GcSlices++; else if (ms > MaxSliceNoGcMs) MaxSliceNoGcMs = ms;
            Slices++; Yield();
            mGc0 = GC.CollectionCount(0);
            mSlice0 = Now();
            if (TotalMs() <= MaxTotalMs) return true;
            Truncated = true;
            return false;
        }

        void Drain()
        {
            while (mQ.Count > 0)
            {
                Work w = mQ.Dequeue();
                Objects++;
                if (!Slice()) { mQ.Clear(); return; }
                if (Span != null) IndexWork(w);
                mDepth = w.Depth; mPk = w.Pk; mRoot = w.Root; mColl = w.Coll;
                try { Visit(w); } catch (Exception) { Errors++; }
                mDepth = -1; mPk = false; mRoot = null; mColl = null;
            }
        }

        static TypeInfo FieldsOf(Type t)
        {
            TypeInfo r;
            if (sFields.TryGetValue(t, out r)) return r;
            List<FieldInfo> l = new List<FieldInfo>();
            for (Type k = t; k != null && k != typeof(object); k = k.BaseType)
                foreach (FieldInfo f in k.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                {
                    Type ft = f.FieldType;
                    if (ft.IsPrimitive || ft.IsEnum || ft.IsPointer || ft == typeof(string) || ft == typeof(IntPtr) || ft == typeof(UIntPtr)) continue;
                    l.Add(f);
                }
            r = new TypeInfo(); r.F = l.ToArray(); r.Inner = Inner(t);
            r.Key = new string[r.F.Length]; r.KeyName = new bool[r.F.Length];
            for (int i = 0; i < r.F.Length; i++) { r.Key[i] = r.F[i].DeclaringType.FullName + "." + r.F[i].Name; r.KeyName[i] = r.F[i].Name.ToLowerInvariant().Contains("key"); }
            sFields[t] = r;
            return r;
        }

        static Loc At(object h, FieldInfo f, int i, LocBox p) { Loc l; l.H = h; l.F = f; l.I = i; l.P = p; return l; }
        static object Get(Loc l)
        {
            if (l.P != null) return l.F.GetValue(Get(l.P.L));
            return l.F == null ? ((Array)l.H).GetValue(l.I) : l.F.GetValue(l.H);
        }
        static void Set(Loc l, object v)
        {
            if (l.P != null) { object pb = Get(l.P.L); l.F.SetValue(pb, v); Set(l.P.L, pb); return; }
            if (l.F == null) ((Array)l.H).SetValue(v, l.I); else l.F.SetValue(l.H, v);
        }

        void Visit(Work w)
        {
            object o = w.O;
            Type t = o.GetType();
            Delegate d = o as Delegate;
            if (d != null)
            {
                Delegate[] all = d.GetInvocationList();
                foreach (Delegate x in all) if (x.Target != null) Push(x.Target, w.Label, w.Hh, false);
                return;
            }
            Array a = o as Array;
            if (a != null)
            {
                Type et = t.GetElementType();
                if (et.IsPrimitive || et.IsEnum || et == typeof(string) || (Prune && !CanReach(et))) return;
                string lab = w.Label ?? t.FullName + "[]";
                if (!lab.EndsWith("[]")) lab += "[]";
                if (a.Rank != 1) return;   // shortcut: multi-dimensional arrays are not walked (none seen holding positions); a census hit would add them
                int lo = a.GetLowerBound(0), n = a.Length;
                for (int i = 0; i < n; i++)
                {
                    object v = a.GetValue(lo + i);
                    if (v == null) continue;
                    Value(v, At(a, null, lo + i, null), lab, w.Hh, w.Keyed, 0);
                    if ((i & 255) == 255 && !Pause()) return;   // truncated past MaxTotalMs
                }
                return;
            }
            TypeInfo ti = FieldsOf(t);
            bool hashSet = ti.Inner && IsHashSet(t);   // a set's elements are its keys (its slot array is not named key)
            mColl = !ti.Inner ? null : (hashSet || o is System.Collections.IDictionary) ? o : w.Coll;
            string innerKey = ti.Inner ? (w.Label ?? t.FullName) + "[]" : null;
            if (Prune && ti.Reach == null) { bool[] re = new bool[ti.F.Length]; for (int i = 0; i < re.Length; i++) re[i] = CanReach(ti.F[i].FieldType); ti.Reach = re; }
            for (int i = 0; i < ti.F.Length; i++)
            {
                if (Prune && !ti.Reach[i]) continue;
                Fields++;
                object v = ti.F[i].GetValue(o);
                if (v == null) continue;
                Value(v, At(o, ti.F[i], 0, null), ti.Inner ? innerKey : ti.Key[i], w.Hh, w.Keyed || (ti.Inner && (ti.KeyName[i] || hashSet)), 0);
            }
        }

        // one value found in a field, an element or a static: a position, a struct to walk, or a reference to queue
        // l is where it lives (a struct inside a struct is written back through it)
        void Value(object v, Loc l, string key, bool hh, bool keyed, int depth)
        {
            Type vt = v.GetType();
            if (IsPos(vt)) { Hit(v, l, key, hh, keyed); return; }
            if (!vt.IsValueType) { Push(v, key, hh, keyed); return; }
            if (vt.IsPrimitive || vt.IsEnum || depth >= 4) return;
            TypeInfo ti = FieldsOf(vt);
            if (ti.F.Length == 0) return;
            LocBox pb = new LocBox(); pb.L = l;
            for (int i = 0; i < ti.F.Length; i++)
            {
                object gv = ti.F[i].GetValue(v);
                if (gv == null) continue;
                Value(gv, At(null, ti.F[i], 0, pb), ti.Inner ? key : ti.Key[i], hh, keyed || (ti.Inner && ti.KeyName[i]), depth + 1);
            }
        }

        // "unless <field>" / "if <field>": is the holder's sibling field set (not its type's default value); a holder that is
        // a struct is read through its container
        string Unless(string key, Loc l)
        {
            string g; bool inv = false;
            if (!mUnless.TryGetValue(key, out g)) { if (!mIf.TryGetValue(key, out g)) return key; inv = true; }
            if (l.F == null) return key;
            object h = l.P != null ? Get(l.P.L) : l.H;
            if (h == null) return key;
            FieldInfo f = F(h.GetType(), g);
            if (f == null) return key;   // no such sibling: the row's own kind
            object v = f.GetValue(h);
            object zero = f.FieldType.IsValueType ? Activator.CreateInstance(f.FieldType) : null;
            bool set = !(v == null ? zero == null : v.Equals(zero));
            if (inv) return set ? key : key + " (" + g + " unset)";
            return set ? key + " (" + g + " set)" : key;
        }
        bool IsFixed(Loc l)
        {
            while (l.P != null) l = l.P.L;
            string f;
            return l.H != null && Fixed.TryGetValue(l.H, out f) && (f == null || (l.F != null && l.F.Name == f));
        }
        // family rule: a field named for a direction, colour or rotation is not a world position [inferred: names; the 61
        // such Vector3 fields of the 1.67 scripts are all directions, colours or rotations, 9 of them read and verified]
        public static string Family(string key)
        {
            string n = key; while (n.EndsWith("[]")) n = n.Substring(0, n.Length - 2);
            n = n.Substring(n.LastIndexOf('.') + 1);
            if (n.StartsWith("m_") || n.StartsWith("s_")) n = n.Substring(2); else if (n.Length > 1 && (n[0] == 'm' || n[0] == 's') && char.IsUpper(n[1])) n = n.Substring(1);
            if (n == "Up") return "direction";
            foreach (string w in new string[] { "Fwd", "Forward", "Direction", "Directions", "Dir", "Normal" }) if (n.EndsWith(w)) return "direction";
            if (n.EndsWith("Offset") || n.EndsWith("Offsets")) return "offset";   // the 8 such EA fields are all offsets [verified 12-04]
            foreach (string w in new string[] { "Color", "Colour", "Colors", "Colours" }) if (n.EndsWith(w)) return "colour";
            return n.EndsWith("Rotation") ? "rotation" : null;
        }

        // cached: Read / Hit look up x, z, pos for every hit (§8.8.39: the lookups were most of the slide tick's cost)
        static readonly Dictionary<Type, Dictionary<string, FieldInfo>> sF = new Dictionary<Type, Dictionary<string, FieldInfo>>();
        static FieldInfo F(Type t, string n)
        {
            Dictionary<string, FieldInfo> m; FieldInfo f;
            if (!sF.TryGetValue(t, out m)) sF[t] = m = new Dictionary<string, FieldInfo>();
            if (!m.TryGetValue(n, out f)) m[n] = f = t.GetField(n, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            return f;
        }

        bool In(float x, float z) { return x >= X0 && x < X1 && z >= Z0 && z < Z1; }
        static bool Exact(float v, float d) { if (d == 0f) return true; float a = (float)(v + d); float b = (float)(a - d); return b == v && (double)a == (double)v + (double)d; }

        // box: a boxed Vector3 or Matrix44; for a Matrix44 the pos row (a Vector4 box) carries x, z
        void Hit(object box, Loc l, string key, bool hh, bool keyed)
        {
            Type bt = box.GetType();
            bool mat = bt.FullName == "Sims3.SimIFace.Matrix44";
            FieldInfo posF = mat ? F(bt, "pos") : null;
            object p = mat ? posF.GetValue(box) : box;
            if (p == null) return;
            FieldInfo fx = F(p.GetType(), "x"), fz = F(p.GetType(), "z");
            if (fx == null || fz == null) { Errors++; return; }
            float x = (float)fx.GetValue(p), z = (float)fz.GetValue(p);
            if (!In(x, z)) return;
            InWindow++;
            key = Unless(key, l);
            bool fixedHit = Fixed.Count > 0 && IsFixed(l);
            if (fixedHit) key += " (world frame)";
            else if (Bits(x) == 0 && Bits(z) == 0 && mZero.ContainsKey(key)) { FieldInfo fy = F(p.GetType(), "y"); if (fy != null && Bits((float)fy.GetValue(p)) == 0) key += " (zero, unset)"; }
            Row row;
            if (!Rows.TryGetValue(key, out row))
            {
                row = new Row(); row.Key = key; row.X = x; row.Z = z;
                Kind k;
                if (keyed) row.Kind = mColl != null ? Kind.Rekey : Kind.Refuse;
                else if (fixedHit) row.Kind = Kind.Leave;
                else if (Table.TryGetValue(key, out k)) row.Kind = k;
                else if (l.P == null && l.F != null && l.F.IsStatic && l.F.IsInitOnly) { row.Family = "constant"; row.Kind = Kind.Leave; }   // a static readonly position is set once by its type initializer: the 14 EA ones are constants or lot-local [verified 12-04]
                else if ((row.Family = Family(key)) != null) row.Kind = Kind.Leave;
                else row.Kind = Kind.Unclassified;
                Rows[key] = row;
            }
            row.Hits++;
            if (hh) row.Household++;
            bool exact = Exact(x, Dx) && Exact(z, Dz);
            if (!exact) row.Inexact++;
            if (!In((float)(x + Dx), (float)(z + Dz))) { if (mPk) row.Parked++; else row.Dropped++; }
            if (row.Kind == Kind.Rekey && keyed && mColl != null && !mColls.ContainsKey(mColl)) mColls[mColl] = null;   // snapshot at the end of Run
            if (Mode == 0) { if (Record && row.Kind == Kind.Shift && exact) { Rec r = new Rec(); r.L = l; r.X = x; r.Z = z; r.Pk = mPk; r.Hh = hh; r.Root = mRoot; mRec.Add(r); } return; }
            if (row.Kind == Kind.Leave || row.Kind == Kind.Refuse || row.Kind == Kind.Derived || row.Kind == Kind.Rekey) return;
            if (!exact) { Skipped++; return; }
            Write(box, posF, p, fx, fz, l, (float)(x + Dx), (float)(z + Dz));
            // round trip: back by the step, then the bits must be the ones read
            Write(box, posF, p, fx, fz, l, (float)((float)(x + Dx) - Dx), (float)((float)(z + Dz) - Dz));
            if ((float)fx.GetValue(p) == x && (float)fz.GetValue(p) == z && Bits((float)fx.GetValue(p)) == Bits(x) && Bits((float)fz.GetValue(p)) == Bits(z)) Moved++;
            else { Mismatches++; Write(box, posF, p, fx, fz, l, x, z); }
        }
        static int Bits(float f) { return BitConverter.ToInt32(BitConverter.GetBytes(f), 0); }

        // the position row of a recorded hit as it is now; false = gone or not a position
        static bool Read(Rec r, out object box, out FieldInfo posF, out object p, out FieldInfo fx, out FieldInfo fz)
        {
            box = Get(r.L); posF = null; p = null; fx = fz = null;
            if (box == null || !IsPos(box.GetType())) return false;
            if (box.GetType().FullName == "Sims3.SimIFace.Matrix44") { posF = F(box.GetType(), "pos"); p = posF.GetValue(box); } else p = box;
            fx = F(p.GetType(), "x"); fz = F(p.GetType(), "z");
            return fx != null && fz != null;
        }

        // every recorded shift holder still holds the value the census read, bit for bit; run in the slide's own tick
        public bool Validate()
        {
            foreach (Rec r in mRec)
            {
                object box, p; FieldInfo posF, fx, fz;
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) return false; if (Bits((float)fx.GetValue(p)) != Bits(r.X) || Bits((float)fz.GetValue(p)) != Bits(r.Z)) return false; }
                catch (Exception) { return false; }
            }
            foreach (KeyValuePair<object, List<long>> c in mColls) { List<long> now = InKeys(c.Key); if (now == null || !Same(now, c.Value)) return false; }
            return true;
        }

        // one-way: the recorded shift holders move by the step (after the native PASS, before the task yields)
        public int Apply()
        {
            int n = 0;
            foreach (Rec r in mRec)
            {
                object box, p; FieldInfo posF, fx, fz;
                // §8.8.39: Refresh read this holder in the same tick (nothing managed runs between it and the native slide)
                if (r.Box != null) { box = r.Box; p = r.P; posF = r.PosF; fx = r.Fx; fz = r.Fz; r.Box = r.P = null; try { Write(box, posF, p, fx, fz, r.L, (float)(r.X + Dx), (float)(r.Z + Dz)); n++; } catch (Exception) { Errors++; } continue; }
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { Errors++; continue; } Write(box, posF, p, fx, fz, r.L, (float)(r.X + Dx), (float)(r.Z + Dz)); n++; }
                catch (Exception) { Errors++; }
            }
            Moved += n;
            foreach (object c in mColls.Keys) { int k = RekeyOne(c, Dx, Dz, null, null); if (k < 0) Errors++; else Rekeyed += k; }
            return n;
        }

        // §8.8.42 round trip of the recorded holders in the Rd tick (RdDelta on a round trip or identity run): each moves by
        // the step and back at once and must read its own bits again (restored on a mismatch); inexact ones are skipped
        public int RoundTrip()
        {
            int n = 0;
            foreach (Rec r in mRec)
            {
                object box, p; FieldInfo posF, fx, fz;
                if (r.Box != null) { box = r.Box; p = r.P; posF = r.PosF; fx = r.Fx; fz = r.Fz; r.Box = r.P = null; }
                else try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { Errors++; continue; } } catch (Exception) { Errors++; continue; }
                if (!(Exact(r.X, Dx) && Exact(r.Z, Dz))) { Skipped++; continue; }
                try
                {
                    Write(box, posF, p, fx, fz, r.L, (float)(r.X + Dx), (float)(r.Z + Dz));
                    Write(box, posF, p, fx, fz, r.L, (float)((float)(r.X + Dx) - Dx), (float)((float)(r.Z + Dz) - Dz));
                    if (Bits((float)fx.GetValue(p)) == Bits(r.X) && Bits((float)fz.GetValue(p)) == Bits(r.Z)) n++;
                    else { Mismatches++; Write(box, posF, p, fx, fz, r.L, r.X, r.Z); }
                }
                catch (Exception) { Errors++; }
            }
            Moved += n;
            RoundTripColls();
            return n;
        }

        static void Write(object box, FieldInfo posF, object p, FieldInfo fx, FieldInfo fz, Loc l, float x, float z)
        {
            fx.SetValue(p, x); fz.SetValue(p, z);
            if (posF != null) posF.SetValue(box, p);
            Set(l, box);
        }

        bool Statics(Type t) { return Statics(t, false); }
        // true: at least one static field was read (a type whose statics can be re-read after a write, §8.8.47)
        // ran: the caller saw the type initializer run (Inits), read without asking again
        bool Statics(Type t, bool ran)
        {
            if (t == null || t.ContainsGenericParameters) return false;
            FieldInfo[] fs;
            try { fs = t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly); }
            catch (Exception) { Errors++; return false; }
            int read = StaticFields;
            bool any = false, init = t.TypeInitializer != null && !ran, unread = false, uninit = false;
            int state = -2;   // the class's initializer state, asked once per type (-2 not asked yet)
            foreach (FieldInfo f in fs)
            {
                if (f.IsLiteral) continue;
                Type ft = f.FieldType;
                if (ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft.IsPointer) continue;
                any = true;
                string key = t.FullName + "." + f.Name;
                if (init)
                {
                    // reading would run the type initializer if it has not run: a classified leave key does not count, a
                    // type that cannot reach a position needs no read (metadata only, nothing initialised), else ask the
                    // native init bit: not run = still the zero default, nothing to shift (its first reader computes it
                    // after the slide); ran = read as any static; unknown = unread (refuses)
                    Kind k;
                    if (Table.TryGetValue(key, out k) && k == Kind.Leave) continue;
                    if (!CanReach(ft)) { SkippedStatics++; continue; }
                    if (state == -2) { state = -1; if (Init != null) try { state = Init(0, f, 0); } catch (Exception) { state = -1; } }
                    if (state == 0) { UninitFields++; if (!uninit) { uninit = true; mUninit.Add(t); mUninitF.Add(f); } continue; }
                    if (state != 1) { UnreadFields++; unread = true; continue; }
                }
                StaticFields++;
                object v;
                try { v = f.GetValue(null); } catch (Exception) { Errors++; continue; }
                if (v == null) continue;
                Value(v, At(null, f, 0, null), key, true, false, 0);
            }
            if (any) StaticTypes++;
            if (unread) UnreadTypes++;
            if (uninit) UninitTypes++;
            return StaticFields > read;
        }

        // ---- §8.8.45 type initializers that run after the census ----
        // A type whose initializer had not run at the census can run it in a later tick (its first use on the sim thread),
        // before the slide: its statics then hold values of the old frame. Watch hands every such type to the native
        // watch (after the census of a one-way slide); Inits, in the slide tick right before the native slide, reads the
        // statics of every watched type whose initializer ran since (one native scan, then a walk of only those);
        // InitsLate, right after the slide, lists the types whose initializer ran inside the slide itself.
        readonly List<Type> mUninit = new List<Type>();
        readonly List<FieldInfo> mUninitF = new List<FieldInfo>();
        bool[] mInitDone;
        public int Watched { get { return mInitDone != null ? mInitDone.Length : 0; } }
        public bool Watch()
        {
            mInitDone = null;
            if (mUninit.Count == 0) return true;
            if (Init == null) { mLate = "statics behind type initializers not watched: no reader"; return false; }
            try
            {
                Init(1, null, 0);
                for (int i = 0; i < mUninitF.Count; i++)
                {
                    if (Init(2, mUninitF[i], 0) != i) { mLate = "statics behind type initializers not watched: " + mUninit[i].FullName; return false; }
                    if ((i & 255) == 255 && !Pause()) { mLate = "statics watch truncated"; return false; }
                }
            }
            catch (Exception) { mLate = "statics behind type initializers not watched: reader threw"; return false; }
            mInitDone = new bool[mUninit.Count];
            return true;
        }
        // the watched types whose state changed since the census (marked done; null entry = state unknown: blocks)
        List<Type> Ran()
        {
            List<Type> l = new List<Type>();
            if (mInitDone == null) return l;
            try
            {
                int i = Init(3, null, 0);
                for (; i >= 0 && i < mInitDone.Length; i = Init(3, null, i + 1))
                {
                    if (mInitDone[i]) continue;
                    if (Init(0, mUninitF[i], 0) != 1) { if (mLate == null) mLate = "type initializer state unknown after the census: " + mUninit[i].FullName; continue; }
                    mInitDone[i] = true; l.Add(mUninit[i]);
                }
                if (i < -1 && mLate == null) mLate = "type initializer watch unreadable";
            }
            catch (Exception) { if (mLate == null) mLate = "type initializer watch threw"; }
            return l;
        }
        // right before the native slide: read the statics of types whose initializer ran since the census (in one go)
        public int Inits()
        {
            List<Type> l = Ran();
            if (l.Count == 0) return 0;
            int b = BudgetMs, total = MaxTotalMs; BudgetMs = -1; MaxTotalMs = int.MaxValue;
            foreach (Type t in l) { Statics(t, true); Drain(); }
            BudgetMs = b; MaxTotalMs = total;
            LateInits += l.Count;
            return l.Count;
        }
        // right after the native slide: the types whose initializer ran between Inits and now
        public List<Type> InitsLate() { return Ran(); }

        // ---- registry (§8.8.29) ----

        // The registry is type metadata, not a census: a root, static type, field or array is skipped only when no object
        // of its declared type, or of any loaded type that can stand in it, can lead to a position through the fields the
        // walk follows. A skipped object's whole subgraph is then position-free, so the walk sees every hit from the same
        // parent, in the same BFS order, with the same household flag: the rows, counts and the shift record equal the full
        // walk's on any heap, including holders created after any earlier walk (docs/022 §8.8.29 item 1, proof there).
        // Conservative where metadata cannot bound the runtime type: object, delegates, generic interfaces, any type an
        // open generic type derives from, anything an array can stand in, and every non-sealed type when an assembly's
        // types could not all be read. Rebuilt when the number of loaded assemblies changes.
        static readonly Dictionary<Type, bool> sReach = new Dictionary<Type, bool>(), sOpen = new Dictionary<Type, bool>();
        static readonly Dictionary<Type, List<Type>> sSubs = new Dictionary<Type, List<Type>>();
        static int sAsm = -1;
        static bool sUnknown;
        public static int IndexedTypes;
        // builds the subtype index when the set of loaded assemblies changed; yield (may be null) runs between assemblies
        public static void Index(Tick yield)
        {
            Assembly[] asms = AppDomain.CurrentDomain.GetAssemblies();
            if (asms.Length == sAsm) return;
            sReach.Clear(); sOpen.Clear(); sSubs.Clear(); sUnknown = false; IndexedTypes = 0;
            foreach (TypeInfo ti in sFields.Values) ti.Reach = null;
            List<Type[]> all = new List<Type[]>();
            foreach (Assembly a in asms)
            {
                Type[] ts;
                try { ts = a.GetTypes(); } catch (ReflectionTypeLoadException e) { ts = e.Types; sUnknown = true; } catch (Exception) { sUnknown = true; continue; }
                all.Add(ts);
                foreach (Type t in ts) if (t != null && t.ContainsGenericParameters) foreach (Type b in Bases(t)) if (b != t) sOpen[b.ContainsGenericParameters ? (b.IsGenericType ? b.GetGenericTypeDefinition() : typeof(object)) : b] = true;
                if (yield != null) yield();
            }
            foreach (Type[] ts in all)
                foreach (Type t in ts)
                {
                    if (t == null || t.ContainsGenericParameters) continue;
                    IndexedTypes++;
                    foreach (Type b in Bases(t))
                    {
                        if (b == t || b.IsSealed || sOpen.ContainsKey(b) || (b.IsGenericType && sOpen.ContainsKey(b.GetGenericTypeDefinition()))) continue;
                        List<Type> l; if (!sSubs.TryGetValue(b, out l)) sSubs[b] = l = new List<Type>();
                        l.Add(t);
                    }
                }
            sAsm = asms.Length;
        }
        // no iterator methods here: the game's mscorlib lacks what csc's iterators call
        static List<Type> Bases(Type t)
        {
            List<Type> l = new List<Type>();
            for (Type b = t; b != null; b = b.BaseType) l.Add(b);
            l.AddRange(t.GetInterfaces());
            return l;
        }
        // true: the type can hold the subtypes the metadata cannot list
        static bool Open(Type x)
        {
            if (x.IsValueType || x.IsArray || x.IsSealed) return false;
            if (sUnknown || x.IsInterface && x.IsGenericType || x.IsAssignableFrom(typeof(object[]))) return true;
            return sOpen.ContainsKey(x) || x.IsGenericType && sOpen.ContainsKey(x.GetGenericTypeDefinition());
        }
        // the types a value of type x can lead to in one step of the walk
        static List<Type> Edges(Type x)
        {
            List<Type> e = new List<Type>();
            if (x.IsPrimitive || x.IsEnum || x.IsPointer || x == typeof(string) || x == typeof(RebaseWalk)
                || typeof(MemberInfo).IsAssignableFrom(x) || typeof(Assembly).IsAssignableFrom(x) || typeof(Module).IsAssignableFrom(x)) return e;   // never pushed
            if (x.IsArray) { e.Add(x.GetElementType()); return e; }
            foreach (FieldInfo f in FieldsOf(x).F) e.Add(f.FieldType);
            List<Type> l;
            if (!x.IsValueType && !x.IsSealed && sSubs.TryGetValue(x, out l)) e.AddRange(l);
            return e;
        }
        // can a value of declared type t lead to a Vector3 or Matrix44 (the index is built on first use)
        public static bool CanReach(Type t)
        {
            if (sAsm < 0) Index(null);
            bool r;
            if (sReach.TryGetValue(t, out r)) return r;
            Dictionary<Type, bool> seen = new Dictionary<Type, bool>();
            Queue<Type> q = new Queue<Type>();
            seen[t] = true; q.Enqueue(t);
            while (q.Count > 0)
            {
                Type x = q.Dequeue();
                if (sReach.TryGetValue(x, out r)) { if (r) { sReach[t] = true; return true; } continue; }   // known false: its closure is too
                if (IsPos(x) || x.ContainsGenericParameters || typeof(Delegate).IsAssignableFrom(x) || Open(x)) { sReach[t] = true; return true; }
                foreach (Type y in Edges(x)) if (!seen.ContainsKey(y)) { seen[y] = true; q.Enqueue(y); }
            }
            foreach (Type x in seen.Keys) sReach[x] = false;   // the whole closure was explored: none of it reaches
            return false;
        }
        // the roots a registry walk visits: those whose type can reach a position
        public static List<object> RegistryRoots(IEnumerable<object> all)
        {
            Index(null);
            List<object> l = new List<object>();
            foreach (object o in all) if (o != null && CanReach(o.GetType())) l.Add(o);
            return l;
        }
        // the static types it visits: a static field that can reach a position (behind a type initializer too: §8.8.45, a
        // field that cannot reach is skipped by the full walk as well)
        public static List<Type> RegistryStatics(IEnumerable<Type> all)
        {
            Index(null);
            List<Type> l = new List<Type>();
            if (all == null) return l;
            foreach (Type t in all)
            {
                if (t == null || t.ContainsGenericParameters) continue;
                FieldInfo[] fs;
                try { fs = t.GetFields(BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly); } catch (Exception) { l.Add(t); continue; }
                foreach (FieldInfo f in fs)
                {
                    Type ft = f.FieldType;
                    if (f.IsLiteral || ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft.IsPointer) continue;
                    if (CanReach(ft)) { l.Add(t); break; }
                }
            }
            return l;
        }

        // §8.8.29 item 2 / 5: the black layer before a slide. NoBlackLayer on the normal path (SplitRender on, HoldMain off):
        // none. Otherwise (the HoldMain path) BlackLayerSkipMs: none when the previous in-window part took < skipMs ms.
        public static bool UseBlackLayer(bool noBlack, bool splitPath, int skipMs, int lastInWindowMs)
        {
            if (noBlack && splitPath) return false;
            return !(skipMs > 0 && lastInWindowMs >= 0 && lastInWindowMs < skipMs);
        }
        // the same verdict: every row with the same kind and the same hit, dropped, inexact and household counts; null = equal
        public static string Diff(RebaseWalk a, RebaseWalk b)
        {
            foreach (Row r in a.Rows.Values)
            {
                Row o; if (!b.Rows.TryGetValue(r.Key, out o)) return "row " + r.Key + " only in the first walk";
                if (o.Kind != r.Kind || o.Hits != r.Hits || o.Dropped != r.Dropped || o.Parked != r.Parked || o.Inexact != r.Inexact || o.Household != r.Household)
                    return "row " + r.Key + ": hits " + r.Hits + " vs " + o.Hits + ", dropped " + r.Dropped + " vs " + o.Dropped + ", household " + r.Household + " vs " + o.Household;
            }
            foreach (string k in b.Rows.Keys) if (!a.Rows.ContainsKey(k)) return "row " + k + " only in the second walk";
            if (a.mRec.Count != b.mRec.Count) return "recorded " + a.mRec.Count + " vs " + b.mRec.Count;
            if (a.UnreadFields != b.UnreadFields) return "unread statics " + a.UnreadFields + " vs " + b.UnreadFields;
            if (a.UninitFields != b.UninitFields) return "uninitialized statics " + a.UninitFields + " vs " + b.UninitFields;
            return null;
        }

        // ---- G-689 re-key: collections keyed by a position (docs/022 §8.2, docs/070 script-keyed) ----
        // Each IDictionary or HashSet with an in-window position key found by the walk, with the in-window keys (x, z bits) in
        // enumeration order as the census read them (null until Snap). Validate compares, Refresh re-reads, Apply re-keys.
        readonly Dictionary<object, List<long>> mColls = new Dictionary<object, List<long>>(new RefEq());
        public int Rekeyed;   // keys moved by Apply / RoundTrip
        public int RekeyRecorded { get { int n = 0; foreach (List<long> l in mColls.Values) if (l != null) n += l.Count; return n; } }
        public int RekeyCollections { get { return mColls.Count; } }

        static bool KeyColl(object o) { return o is System.Collections.IDictionary || IsHashSet(o.GetType()); }
        static readonly Dictionary<Type, bool> sSet = new Dictionary<Type, bool>();
        static bool IsHashSet(Type t) { bool r; if (!sSet.TryGetValue(t, out r)) sSet[t] = r = t.IsGenericType && t.GetGenericTypeDefinition().FullName == "System.Collections.Generic.HashSet`1"; return r; }
        static float Unbits(int b) { return BitConverter.ToSingle(BitConverter.GetBytes(b), 0); }
        static long Pack(float x, float z) { return ((long)Bits(x) << 32) | (uint)Bits(z); }

        // keys of a collection in enumeration order, with their values (a hash set: values null)
        static void Entries(object c, List<object> ks, List<object> vs)
        {
            System.Collections.IDictionary d = c as System.Collections.IDictionary;
            if (d != null) { System.Collections.IDictionaryEnumerator e = d.GetEnumerator(); while (e.MoveNext()) { ks.Add(e.Key); vs.Add(e.Value); } return; }
            foreach (object k in (System.Collections.IEnumerable)c) { ks.Add(k); vs.Add(null); }
        }
        // x, z of a key position (a Vector3, or the pos row of a Matrix44); false: not a position
        static bool KeyXZ(object k, out float x, out float z)
        {
            x = z = 0f;
            if (k == null || !IsPos(k.GetType())) return false;
            object p = k.GetType().FullName == "Sims3.SimIFace.Matrix44" ? F(k.GetType(), "pos").GetValue(k) : k;
            FieldInfo fx = F(p.GetType(), "x"), fz = F(p.GetType(), "z");
            if (fx == null || fz == null) return false;
            x = (float)fx.GetValue(p); z = (float)fz.GetValue(p);
            return true;
        }
        // a copy of the boxed key with x, z set (the stored key is never written in place: its bucket is from the old hash)
        static object WithXZ(object k, float x, float z)
        {
            object nk = RuntimeHelpers.GetObjectValue(k);   // a new box of the same struct value
            bool mat = k.GetType().FullName == "Sims3.SimIFace.Matrix44";
            FieldInfo posF = mat ? F(k.GetType(), "pos") : null;
            object p = mat ? posF.GetValue(nk) : nk;
            F(p.GetType(), "x").SetValue(p, x); F(p.GetType(), "z").SetValue(p, z);
            if (mat) posF.SetValue(nk, p);
            return nk;
        }
        // the in-window position keys in enumeration order (packed x, z bits); null: the collection faulted
        List<long> InKeys(object c)
        {
            try
            {
                List<object> ks = new List<object>(), vs = new List<object>(); Entries(c, ks, vs);
                List<long> l = new List<long>(); float x, z;
                foreach (object k in ks) if (KeyXZ(k, out x, out z) && In(x, z)) l.Add(Pack(x, z));
                return l;
            }
            catch (Exception) { return null; }
        }
        static bool Same(List<long> a, List<long> b) { if (b == null || a.Count != b.Count) return false; for (int i = 0; i < a.Count; i++) if (a[i] != b[i]) return false; return true; }

        // re-key one collection: the selected keys move by (dx, dz). Selected = in the window and exact by the step (only null),
        // else the keys whose new bits are in only (the way back of a round trip). Every entry is taken out in enumeration
        // order and put back in that order after Clear: a Dictionary refills its slots from 0 in Add order, so the entry
        // order (FireFightingJob picks from Keys by index) is kept [verified: selftest on .NET Framework; Mono 2.x
        // Dictionary has the same slot cursor reset in Clear, inferred]. Returns the keys moved, -1 when two keys collide
        // after the shift (the collection is then put back as it was). moved: the new key bits (for the way back).
        int RekeyOne(object c, float dx, float dz, Dictionary<long, bool> only, Dictionary<long, bool> moved)
        {
            List<object> ks = new List<object>(), vs = new List<object>();
            try { Entries(c, ks, vs); } catch (Exception) { return -1; }
            List<object> nk = new List<object>(ks); int n = 0; float x, z;
            for (int i = 0; i < ks.Count; i++)
            {
                if (!KeyXZ(ks[i], out x, out z)) continue;
                if (only != null ? !only.ContainsKey(Pack(x, z)) : !(In(x, z) && Exact(x, dx) && Exact(z, dz))) continue;
                float nx = (float)(x + dx), nz = (float)(z + dz);
                nk[i] = WithXZ(ks[i], nx, nz); n++;
                if (moved != null) moved[Pack(nx, nz)] = true;
            }
            if (n == 0) return 0;
            if (!Refill(c, nk, vs)) { Refill(c, ks, vs); return -1; }
            return n;
        }
        static bool Refill(object c, List<object> ks, List<object> vs)
        {
            System.Collections.IDictionary d = c as System.Collections.IDictionary;
            Type t = c.GetType();
            MethodInfo add = d != null ? null : t.GetMethod("Add", new Type[] { t.GetGenericArguments()[0] });
            if (d != null) d.Clear(); else t.GetMethod("Clear", Type.EmptyTypes).Invoke(c, null);
            bool ok = true;
            for (int i = 0; i < ks.Count; i++)
            {
                if (d != null) { if (d.Contains(ks[i])) ok = false; else d.Add(ks[i], vs[i]); }
                else if (!(bool)add.Invoke(c, new object[] { ks[i] })) ok = false;
            }
            return ok;
        }
        // end of Run: snapshot new collections; a round trip walk (mode 2) moves each by the step and back at once
        void Snap(bool roundTrip)
        {
            List<object> cs = new List<object>(mColls.Keys);
            foreach (object c in cs) if (mColls[c] == null) mColls[c] = InKeys(c) ?? new List<long>();
            if (roundTrip) RoundTripColls();
        }
        // every recorded collection: +d then -d; the whole key sequence must equal the one before, bit for bit
        void RoundTripColls()
        {
            foreach (object c in new List<object>(mColls.Keys))
            {
                List<object> k0 = new List<object>(), v0 = new List<object>();
                try { Entries(c, k0, v0); } catch (Exception) { Errors++; continue; }
                Dictionary<long, bool> mv = new Dictionary<long, bool>();
                int a = RekeyOne(c, Dx, Dz, null, mv);
                if (a <= 0) { if (a < 0) Mismatches++; continue; }
                int b = RekeyOne(c, -Dx, -Dz, mv, null);
                List<object> k1 = new List<object>(), v1 = new List<object>(); Entries(c, k1, v1);
                bool same = b == a && k1.Count == k0.Count;
                for (int i = 0; same && i < k0.Count; i++) { float x0, z0, x1, z1; same = KeyXZ(k0[i], out x0, out z0) ? KeyXZ(k1[i], out x1, out z1) && Pack(x0, z0) == Pack(x1, z1) : Equals(k0[i], k1[i]); same &= ReferenceEquals(v0[i], v1[i]) || Equals(v0[i], v1[i]); }
                if (same) Rekeyed += a;
                else { Mismatches++; Refill(c, k0, v0); }
            }
        }

        // Route.AddDestinationLocationCallbacks (SimIFace Route.cs 286, static): keys are 20 m cells, (int)(v * 0.05f) for x
        // and z, (int)y, not positions, so the walk's window test never sees them [verified]. No game script calls the
        // Vector3 overload of AddAddDestinationCallback (Steam 1.67 decompile) [verified], so in a vanilla game it is null;
        // a mod can fill it. Re-key: the 20 m of cell c in the window move to [20c + d, 20c + 20 + d), which is one cell when
        // d is a multiple of 20 (exact) and else covers two: both get the cell's callbacks (widened by up to 20 m, counted).
        // A target reached from two source cells gets the union of their invocation lists, each delegate once.
        // shortcut: widening on a non-multiple-of-20 step; exact only with the original location, which EA does not keep.
        public static int RekeyCells(System.Collections.IDictionary d, float x0, float x1, float z0, float z1, int dx, int dz, out int widened)
        {
            widened = 0;
            if (d == null || d.Count == 0) return 0;
            List<object> ks = new List<object>(), vs = new List<object>(); Entries(d, ks, vs);
            List<object> nk = new List<object>(), nv = new List<object>(); int n = 0;
            for (int i = 0; i < ks.Count; i++)
            {
                float cx, cz; if (!KeyXZ(ks[i], out cx, out cz)) { Put(nk, nv, ks[i], vs[i]); continue; }
                if (!(cx * 20f >= x0 && cx * 20f < x1 && cz * 20f >= z0 && cz * 20f < z1)) { Put(nk, nv, ks[i], vs[i]); continue; }
                int ax = (int)Math.Floor((cx * 20f + dx) / 20f), bx = (int)Math.Floor((cx * 20f + 19.999f + dx) / 20f);
                int az = (int)Math.Floor((cz * 20f + dz) / 20f), bz = (int)Math.Floor((cz * 20f + 19.999f + dz) / 20f);
                if (bx != ax || bz != az) widened++;
                for (int tx = ax; tx <= bx; tx++) for (int tz = az; tz <= bz; tz++) Put(nk, nv, WithXZ(ks[i], tx, tz), vs[i]);
                n++;
            }
            d.Clear();
            for (int i = 0; i < nk.Count; i++) d[nk[i]] = nv[i];
            return n;
        }
        static void Put(List<object> ks, List<object> vs, object k, object v)
        {
            int at = ks.IndexOf(k);   // boxed Vector3 Equals: field by field
            if (at < 0) { ks.Add(k); vs.Add(v); return; }
            Delegate a = vs[at] as Delegate, b = v as Delegate;
            if (a == null || b == null) return;   // shortcut: a non-delegate value reached from two cells keeps the first
            foreach (Delegate x in b.GetInvocationList()) if (Array.IndexOf(a.GetInvocationList(), x) < 0) a = Delegate.Combine(a, x);
            vs[at] = a;
        }

        // ---- verdict ----

        public int Count(Kind k) { int n = 0; foreach (Row r in Rows.Values) if (r.Kind == k) n += r.Hits; return n; }
        public int Keys(Kind k) { int n = 0; foreach (Row r in Rows.Values) if (r.Kind == k) n++; return n; }

        // null: a one-way slide may run; else why not
        public string Block()
        {
            if (mLate != null) return mLate;
            if (Truncated) return "walk-truncated at " + MaxObjects + " objects";
            int un = Count(Kind.Unclassified), rf = Count(Kind.Refuse);
            if (un > 0) return "unclassified script positions: " + un + " hits in " + Keys(Kind.Unclassified) + " fields";
            if (rf > 0) return "refuse-class script positions: " + rf + " hits in " + Keys(Kind.Refuse) + " fields";
            if (UnreadFields > 0) return "statics behind type initializers not read: " + UnreadFields + " fields in " + UnreadTypes + " types";
            int dropped = 0, inexact = 0, hh = 0;
            foreach (Row r in Rows.Values) if (r.Kind == Kind.Shift || r.Kind == Kind.Rekey) { dropped += r.Dropped; inexact += r.Inexact; if (r.Dropped > 0) hh += r.Household; }
            if (dropped > 0) return "shift positions in the dropped column: " + dropped + " (household scope " + hh + ")";
            if (inexact > 0) return "shift positions not exact by the step: " + inexact;
            return null;
        }

        // ---- delta (docs/022 §8.8.39, [Rebase] RdDelta): the census runs in slices before the slide tick; the tick only
        // re-checks what changed since. KeepRoots makes Run keep its root set. Delta walks the roots that are new since
        // (the visited set is kept, so only objects the census did not see are entered) and re-reads every recorded holder:
        // a gone holder is dropped, a value that moved is taken as it is now (dropped when it left the window, a block when
        // it is now inexact or in the dropped column and not parked). The result is the census a fresh walk would record
        // for every root and holder the census or the delta reached; a removed root's holders stay recorded (shifting a
        // destroyed object is harmless). A holder attached after the census under an object the census already visited (not a
        // new root) is seen only with the dirty-page pass (§8.8.47, DirtyPages set); without it that gap stays [inferred].
        public bool KeepRoots;
        readonly Dictionary<object, bool> mRoots = new Dictionary<object, bool>(new RefEq());
        string mLate;
        public int NewRoots, GoneRoots, Refreshed, GoneHolders; public long RootCheckUs;   // new-root check + walk of the last Delta
        public int RootCount { get { return mRoots.Count; } }
        // budgetMs < 0: in one go (the slide tick); else in slices with Yield (the catch-up before the tick)
        public int Delta(List<object> current, Scope scope, int budgetMs)
        {
            // current is a set (the game's object list): matched = current minus new, gone = kept roots not matched.
            // Gone roots stay in the kept set until the next census (their holders stay recorded: harmless, see above).
            long t0 = Now();
            List<object> add = new List<object>(); int live = 0;
            foreach (object r in current) { if (r == null) continue; live++; if (!mRoots.ContainsKey(r)) add.Add(r); }
            GoneRoots = mRoots.Count - (live - add.Count); NewRoots += add.Count;
            int ms = Ms, b = BudgetMs, total = MaxTotalMs; BudgetMs = budgetMs; if (budgetMs < 0) MaxTotalMs = int.MaxValue;
            Run(add, scope, null);
            RootCheckUs = Now() - t0;
            if (DirtyPages != null && DirtyOff == null) DirtyPass();
            Ms = ms; BudgetMs = b; MaxTotalMs = total;
            Refresh();
            return add.Count;
        }
        void Refresh()
        {
            for (int i = mRec.Count - 1; i >= 0; i--)
            {
                Rec r = mRec[i];
                object box, p; FieldInfo posF, fx, fz; float x, z;
                try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { mRec.RemoveAt(i); GoneHolders++; continue; } x = (float)fx.GetValue(p); z = (float)fz.GetValue(p); }
                catch (Exception) { mRec.RemoveAt(i); GoneHolders++; continue; }
                r.Box = box; r.P = p; r.PosF = posF; r.Fx = fx; r.Fz = fz;
                if (Bits(x) == Bits(r.X) && Bits(z) == Bits(r.Z)) continue;
                Refreshed++;
                if (!In(x, z)) { r.Box = r.P = null; mRec.RemoveAt(i); continue; }   // left the window: a fresh walk would not see it as a hit
                r.X = x; r.Z = z;
                if (!(Exact(x, Dx) && Exact(z, Dz))) { if (mLate == null) mLate = "shift position not exact by the step after the census: (" + x + ", " + z + ")"; continue; }
                if (!In((float)(x + Dx), (float)(z + Dz)) && !r.Pk && mLate == null) mLate = "shift position moved into the dropped column after the census: (" + x + ", " + z + ")";
            }
            // G-689: the in-window keys of each recorded collection as they are now; a new key must be exact and stay in the window
            List<object> cs = new List<object>(mColls.Keys);
            foreach (object c in cs)
            {
                List<long> now = InKeys(c);
                if (now == null) { mColls.Remove(c); GoneHolders++; continue; }
                foreach (long b in now)
                {
                    float x = Unbits((int)(b >> 32)), z = Unbits((int)b);
                    if (!(Exact(x, Dx) && Exact(z, Dz))) { if (mLate == null) mLate = "rekey position not exact by the step after the census: (" + x + ", " + z + ")"; }
                    else if (!In((float)(x + Dx), (float)(z + Dz)) && mLate == null) mLate = "rekey position moved into the dropped column after the census: (" + x + ", " + z + ")";
                }
                mColls[c] = now;
            }
        }
        // ---- late holders (docs/022 §8.8.47, [Rebase] RdDirty): the census indexes every visited object by the pages of its
        // span and every read static type by its static storage page; Delta re-visits what sits on pages written since the
        // census was armed (the native write-watch union, DirtyPages), so a holder attached under a visited object (field
        // set, collection add, array store), a value that entered the window or got its tag set, and a re-pointed static
        // are recorded exactly as a fresh walk would. Unknown span (0): re-visited at every Delta. Detached subgraphs keep
        // their records like gone roots (shifting an object no root reaches any more is harmless).
        // Row counts: a re-visit counts its hits again (Hits, Household, InWindow and Fields grow per pass; Dropped and
        // Inexact grow only for a hit that is dropped or inexact now), so Block() refuses for every new dropped, inexact,
        // unclassified or refuse hit; the counts are no longer a census of distinct holders after a dirty pass.
        public delegate long SpanOf(object o);         // firstPage << 32 | lastPage, 0 = unknown
        public delegate long StaticSpan(Type t);
        public delegate int[] Pages();                 // pages written since arm, ascending; null = not available
        public SpanOf Span; public StaticSpan StaticSpanOf; public Pages DirtyPages;
        public string DirtyOff;                        // set when DirtyPages failed: Delta is the root check and refresh only
        public int DirtyPageCount, DirtyObjects, DirtyStatics, NewHolders, UnknownSpan; public long DirtyUs;   // the last Delta's pass
        readonly List<Work> mWorks = new List<Work>();
        readonly Dictionary<int, List<int>> mPageIdx = new Dictionary<int, List<int>>();   // page -> index in mWorks
        readonly List<int> mUnknown = new List<int>();
        readonly Dictionary<int, List<Type>> mStaticIdx = new Dictionary<int, List<Type>>();
        readonly List<Type> mStaticUnknown = new List<Type>();
        static bool PageRange(long s, out int a, out int b)
        {
            a = (int)(s >> 32); b = (int)(s & 0xFFFFFFFFL);
            return s != 0 && b >= a && b - a <= 65536;   // more than 256 MB: not a real span, treated as unknown
        }
        void IndexWork(Work w)
        {
            long s = 0; try { s = Span(w.O); } catch (Exception) { }
            int id = mWorks.Count, a, b; mWorks.Add(w);
            if (!PageRange(s, out a, out b)) { mUnknown.Add(id); return; }
            for (int p = a; p <= b; p++) { List<int> l; if (!mPageIdx.TryGetValue(p, out l)) mPageIdx[p] = l = new List<int>(2); l.Add(id); }
        }
        void IndexStatic(Type t)
        {
            long s = 0; try { s = StaticSpanOf(t); } catch (Exception) { }
            int a, b;
            if (!PageRange(s, out a, out b)) { mStaticUnknown.Add(t); return; }
            for (int p = a; p <= b; p++) { List<Type> l; if (!mStaticIdx.TryGetValue(p, out l)) mStaticIdx[p] = l = new List<Type>(1); l.Add(t); }
        }
        static Loc Top(Loc l) { while (l.P != null) l = l.P.L; return l; }
        void DirtyPass()
        {
            long t0 = Now();
            int[] pages = null;
            try { pages = DirtyPages(); } catch (Exception) { }
            if (pages == null) { DirtyOff = "dirty pages not readable"; return; }
            Dictionary<object, bool> objs = new Dictionary<object, bool>(new RefEq());
            List<int> ids = new List<int>();
            Dictionary<Type, bool> st = new Dictionary<Type, bool>();
            foreach (int p in pages)
            {
                List<int> l; List<Type> lt;
                if (mPageIdx.TryGetValue(p, out l)) foreach (int id in l) if (!objs.ContainsKey(mWorks[id].O)) { objs[mWorks[id].O] = true; ids.Add(id); }
                if (mStaticIdx.TryGetValue(p, out lt)) foreach (Type t in lt) st[t] = true;
            }
            foreach (int id in mUnknown) if (!objs.ContainsKey(mWorks[id].O)) { objs[mWorks[id].O] = true; ids.Add(id); }
            foreach (Type t in mStaticUnknown) st[t] = true;
            // the re-visit records every holder of these objects and types again: their old records go first (no duplicates)
            int before = mRec.Count;
            mRec.RemoveAll(delegate(Rec r) { Loc top = Top(r.L); return top.H != null ? objs.ContainsKey(top.H) : top.F != null && st.ContainsKey(top.F.DeclaringType); });
            foreach (int id in ids)
            {
                if (!Slice()) { mQ.Clear(); break; }
                Work w = mWorks[id];
                mDepth = w.Depth; mPk = w.Pk; mRoot = w.Root;
                try { Visit(w); } catch (Exception) { Errors++; }   // pushes unseen references: Drain walks and indexes them
                mDepth = -1; mPk = false; mRoot = null;
            }
            Drain();
            foreach (Type t in st.Keys) { if (!Slice()) break; mRoot = t; Statics(t); mRoot = null; Drain(); }
            DirtyPageCount = pages.Length; DirtyObjects = ids.Count; DirtyStatics = st.Count; UnknownSpan = mUnknown.Count;
            NewHolders = mRec.Count - before; DirtyUs = Now() - t0;
        }
        public string DirtyLine()
        {
            return DirtyOff != null ? "off (" + DirtyOff + ")" : "pages " + DirtyPageCount + ", objects " + DirtyObjects + ", statics " + DirtyStatics + ", new holders " + NewHolders
                + ", unknown-span " + UnknownSpan + ", ms " + (DirtyUs / 1000.0).ToString("0.0");
        }

        // ---- idle slack (docs/022 §8.8.47, [Rebase] RdIdle, Rodney 12-04: background work only in a light tick's slack) ----
        // At each yield of the walk: sleep one tick, read the sim loop's frame counter and the frame limiter's idle time of
        // the last iteration (s3 ts3native_simframe). Slack = that idle + the time the walk itself spent in that iteration
        // (our work ate that idle), added back only while the limiter still idled (idle > 0): an iteration with no idle was
        // full, by an unknown amount, so it counts as heavy. Slack under FloorUs: no work, sleep again (a heavy tick does no
        // census work). The budget leaves FloorUs / 2 of the slack as headroom so the limiter keeps idling (the reading stays
        // alive) [inferred: tune by measurement]. Never refuses: the slide waits behind the gate.
        public sealed class IdleGate
        {
            public delegate long Frame(int i);   // 1 frames, 3 lastIdleUs; < 0 missing
            public Frame Read; public Clock NowUs; public Tick Sleep;
            public long CapUs = 8000, FloorUs = 500; public int StuckYields = 600;
            public int Ticks, Waited; public long WorkUs, WaitUs, SlackSumUs, SlackMaxUs, LastSlackUs; public bool Lost;
            long mRun0 = -1, mOwnUs, mFrames = long.MinValue;
            // the next slice's budget in microseconds after sleeping through every tick without slack; -1: signal lost
            // (a read failed or the frame counter stopped for StuckYields yields): the caller falls back to its fixed rule
            public long Next()
            {
                if (Lost) return -1;
                EndWork();
                int same = 0;
                for (;;)
                {
                    long y0 = NowUs();
                    Sleep();
                    long b = Once(y0, ref same);
                    if (b != 0) return b;
                }
            }
            // the work since the last budget ends (its time is added back to the next reading's slack)
            public void EndWork() { if (mRun0 >= 0) { long now = NowUs(); mOwnUs += now - mRun0; WorkUs += now - mRun0; mRun0 = -1; } }
            // one reading after a sleep that started at y0 (§8.8.48: the lazy task reads once per tick, never loops):
            // the budget in microseconds, 0 no slack or the same iteration, -1 signal lost; same counts readings of one iteration
            public long Once(long y0, ref int same)
            {
                if (Lost) return -1;
                long f = Read(1), idle = Read(3);
                if (f < 0 || idle < 0) { Lost = true; return -1; }
                if (f == mFrames) { if (++same > StuckYields) { Lost = true; return -1; } return 0; }   // same iteration: no new reading
                long slack = idle + (idle > 0 && f == mFrames + 1 ? mOwnUs : 0);
                mFrames = f; mOwnUs = 0; LastSlackUs = slack;
                if (slack > CapUs) slack = CapUs;
                if (slack < FloorUs) { Waited++; WaitUs += NowUs() - y0; return 0; }
                Ticks++; SlackSumUs += slack; if (slack > SlackMaxUs) SlackMaxUs = slack;
                mRun0 = NowUs();
                return slack - FloorUs / 2;
            }
            public string Line(int objects)
            {
                if (mRun0 >= 0) { long now = NowUs(); WorkUs += now - mRun0; mOwnUs += now - mRun0; mRun0 = now; }
                return "census objects " + objects + ", worked " + (WorkUs / 1000) + " ms in " + Ticks + " ticks, waited " + Waited + " ticks (" + (WaitUs / 1000) + " ms) with no slack, slack mean "
                    + (Ticks > 0 ? SlackSumUs / Ticks / 1000.0 : 0).ToString("0.00") + " ms / max " + (SlackMaxUs / 1000.0).ToString("0.00") + " ms" + (Lost ? ", signal lost (fixed target)" : "");
            }
        }

        // ---- lazy shift (docs/022 §8.8.48, [Rebase] RdLazy, Rd gap 2): at the slide tick Split keeps in mRec only the holders
        // of roots in active use (NOW: a household-flag holder, a static's, a root the caller's Where calls now, a root
        // owning an object whose pages cannot be watched, and every root a NOW root reaches); Apply shifts those in the tick.
        // The rest (LATER) stay pending by root, in the caller's order (visible first, then nearest to a household Sim), and
        // are shifted by Touch* (a gate entry is about to let the sim at the root: its lot, its cell, the root itself),
        // ShiftDirty (a page of the root's objects was written) and LazyTick (the slack). A root is shifted with every
        // pending root its objects reach (Edge, recorded when a walk from one root meets an object first reached from
        // another), so code running on it never reads a pending holder of another root. Each holder is shifted by the value
        // it holds now (ShiftOne): the recorded bits -> recorded + step (what Apply writes); recorded + step -> already in the
        // new frame (left); any other value -> written by sim code after the slide (left, counted rewritten).
        public bool Lazy;                              // set before Run: household roots first, then statics, root edges recorded
        readonly Dictionary<object, bool> mFarRoot = new Dictionary<object, bool>(new RefEq());   // Lazy: non-household roots (the static walk stops at them)
        readonly Dictionary<object, bool> mCbRoot = new Dictionary<object, bool>(new RefEq());    // Lazy: far roots a static's delegate calls back (NOW)
        public int StaticCallbackRoots, LazyTask, LazyUse;
        public sealed class Place { public bool Now, Visible; public float Dist; public ulong Lot; public long Cell; }
        public delegate Place Where(object root);      // null or a throw: now (unknown scope counts as in use)
        sealed class Pend { public object Root; public Place P; public List<Rec> Recs = new List<Rec>(); public bool Done; }
        readonly Dictionary<object, Dictionary<object, bool>> mEdges = new Dictionary<object, Dictionary<object, bool>>(new RefEq());
        readonly Dictionary<object, Pend> mPend = new Dictionary<object, Pend>(new RefEq());
        readonly Dictionary<ulong, List<Pend>> mPendLot = new Dictionary<ulong, List<Pend>>();
        readonly Dictionary<long, List<Pend>> mPendCell = new Dictionary<long, List<Pend>>();
        List<Pend> mOrder = new List<Pend>();
        int mNext;
        public int NowCount, LaterCount, Pending, LazySlack, LazyDemand, LazyDirty, LazyAlready, LazyRewritten, LazyGone, LazySlackTicks, LazyNoSlackTicks;
        void Edge(object from, object to)
        {
            if (from == null || to == null || ReferenceEquals(from, to)) return;
            Dictionary<object, bool> s;
            if (!mEdges.TryGetValue(from, out s)) mEdges[from] = s = new Dictionary<object, bool>(new RefEq());
            s[to] = true;
        }
        // after Delta(-1), before the native slide (old-frame positions); returns the LATER holder count
        public int Split(Where where)
        {
            Dictionary<object, List<Rec>> by = new Dictionary<object, List<Rec>>(new RefEq());
            Dictionary<object, bool> now = new Dictionary<object, bool>(new RefEq());
            Dictionary<object, Place> place = new Dictionary<object, Place>(new RefEq());
            List<Rec> rootless = new List<Rec>();
            foreach (Rec r in mRec)
            {
                if (r.Root == null) { rootless.Add(r); continue; }
                List<Rec> l; if (!by.TryGetValue(r.Root, out l)) by[r.Root] = l = new List<Rec>();
                l.Add(r);
                if (r.Hh || r.Root is Type || mCbRoot.ContainsKey(r.Root)) now[r.Root] = true;   // household, static and static-callback roots are always NOW
            }
            foreach (int id in mUnknown) if (mWorks[id].Root != null) now[mWorks[id].Root] = true;   // no page to watch: no dirty proof
            foreach (object root in by.Keys)
            {
                if (now.ContainsKey(root)) continue;
                Place p = null; try { p = where(root); } catch (Exception) { p = null; }
                if (p == null || p.Now) now[root] = true; else place[root] = p;
            }
            // what a NOW root reaches is NOW (statics excepted: their edges reach most of the heap, see §8.8.48)
            Queue<object> q = new Queue<object>();
            foreach (object r in now.Keys) if (!(r is Type)) q.Enqueue(r);
            while (q.Count > 0)
            {
                Dictionary<object, bool> s;
                if (!mEdges.TryGetValue(q.Dequeue(), out s)) continue;
                foreach (object t in s.Keys) if (!now.ContainsKey(t)) { now[t] = true; q.Enqueue(t); }
            }
            mRec.Clear(); mRec.AddRange(rootless);
            mPend.Clear(); mPendLot.Clear(); mPendCell.Clear(); mOrder = new List<Pend>(); mNext = 0;
            foreach (KeyValuePair<object, List<Rec>> kv in by)
            {
                if (now.ContainsKey(kv.Key)) { mRec.AddRange(kv.Value); continue; }
                Pend e = new Pend(); e.Root = kv.Key; e.P = place[kv.Key]; e.Recs = kv.Value;
                foreach (Rec r in e.Recs) r.Box = r.P = null;   // read again at its shift (Refresh cached the slide tick's box)
                mPend[kv.Key] = e; mOrder.Add(e);
                List<Pend> l;
                if (e.P.Lot != 0) { if (!mPendLot.TryGetValue(e.P.Lot, out l)) mPendLot[e.P.Lot] = l = new List<Pend>(); l.Add(e); }
                if (!mPendCell.TryGetValue(e.P.Cell, out l)) mPendCell[e.P.Cell] = l = new List<Pend>(); l.Add(e);
            }
            mOrder.Sort(delegate(Pend a, Pend b) { if (a.P.Visible != b.P.Visible) return a.P.Visible ? -1 : 1; int c = a.P.Dist.CompareTo(b.P.Dist); return c != 0 ? c : a.Recs.Count.CompareTo(b.Recs.Count); });
            StaticCallbackRoots = mCbRoot.Count;
            NowCount = mRec.Count; LaterCount = 0; foreach (Pend e in mOrder) LaterCount += e.Recs.Count;
            Pending = LaterCount;
            return LaterCount;
        }
        public bool IsPending(object root) { Pend e; return root != null && mPend.TryGetValue(root, out e) && !e.Done; }
        // the root and every pending root its objects reach; returns the holders shifted
        int ShiftRoot(Pend first)
        {
            int n = 0;
            Stack<Pend> st = new Stack<Pend>(); st.Push(first);
            while (st.Count > 0)
            {
                Pend e = st.Pop();
                if (e.Done) continue;
                e.Done = true;
                foreach (Rec r in e.Recs) { n += ShiftOne(r); Pending--; }
                Dictionary<object, bool> s; Pend t;
                if (mEdges.TryGetValue(e.Root, out s)) foreach (object o in s.Keys) if (mPend.TryGetValue(o, out t) && !t.Done) st.Push(t);
            }
            return n;
        }
        int ShiftOne(Rec r)
        {
            object box, p; FieldInfo posF, fx, fz; float x, z;
            try { if (!Read(r, out box, out posF, out p, out fx, out fz)) { LazyGone++; return 0; } x = (float)fx.GetValue(p); z = (float)fz.GetValue(p); }
            catch (Exception) { LazyGone++; return 0; }
            float nx = (float)(r.X + Dx), nz = (float)(r.Z + Dz);
            if (Bits(x) == Bits(r.X) && Bits(z) == Bits(r.Z)) { try { Write(box, posF, p, fx, fz, r.L, nx, nz); Moved++; return 1; } catch (Exception) { Errors++; return 0; } }
            if (Bits(x) == Bits(nx) && Bits(z) == Bits(nz)) LazyAlready++; else LazyRewritten++;
            return 0;
        }
        int Touch(List<Pend> l) { int n = 0; if (l != null) foreach (Pend e in l) if (!e.Done) n += ShiftRoot(e); LazyDemand += n; return n; }
        // gate entries: a root itself (a Sim about to route, an object about to be used), a lot, a cell (new-frame key)
        public int TouchRoot(object root) { Pend e; if (root == null || !mPend.TryGetValue(root, out e) || e.Done) return 0; int n = ShiftRoot(e); LazyDemand += n; return n; }
        public int TouchLot(ulong lot) { List<Pend> l; return lot != 0 && mPendLot.TryGetValue(lot, out l) ? Touch(l) : 0; }
        public int TouchCell(long cell) { List<Pend> l; return mPendCell.TryGetValue(cell, out l) ? Touch(l) : 0; }
        // §8.8.49 touch gate: an interaction starting (its actor and target) and a script task about to resume (its owner, from
        // the native task gate) shift their pending roots first
        public int TouchUse(object actor, object target) { int n = TouchRoot(actor); if (!ReferenceEquals(actor, target)) n += TouchRoot(target); LazyUse += n; return n; }
        public int TouchTask(object owner) { int n = TouchRoot(owner); LazyTask += n; return n; }
        public List<object> PendingRoots() { List<object> l = new List<object>(); foreach (Pend e in mOrder) if (!e.Done) l.Add(e.Root); return l; }
        public int ShiftAll() { int n = 0; foreach (Pend e in mOrder) if (!e.Done) n += ShiftRoot(e); return n; }
        // a page of a pending root's object was written since the watch was (re-)armed: that root shifts now
        public int ShiftDirty()
        {
            if (Pending <= 0 || DirtyPages == null) return 0;
            int[] pages = null; try { pages = DirtyPages(); } catch (Exception) { }
            if (pages == null) return ShiftAll();   // the watch is gone: no proof left, everything shifts now
            int n = 0;
            foreach (int pg in pages)
            {
                List<int> l; if (!mPageIdx.TryGetValue(pg, out l)) continue;
                foreach (int id in l) { Pend e; object root = mWorks[id].Root; if (root != null && mPend.TryGetValue(root, out e) && !e.Done) n += ShiftRoot(e); }
            }
            LazyDirty += n;
            return n;
        }
        // one tick of the lazy task: the dirty proof always; pending holders in order only with slack >= floorUs
        public int LazyTick(long slackUs, long floorUs)
        {
            ShiftDirty();
            if (Pending <= 0) return 0;
            if (slackUs < floorUs) { LazyNoSlackTicks++; return 0; }
            LazySlackTicks++;
            long t0 = Now(); int n = 0;
            while (mNext < mOrder.Count)
            {
                Pend e = mOrder[mNext];
                if (!e.Done) n += ShiftRoot(e);
                mNext++;
                if (Now() - t0 >= slackUs) break;
            }
            LazySlack += n;
            return n;
        }
        public string LazyLine()
        {
            return "shifted " + LazySlack + " pending in slack, " + LazyDemand + " on demand (task gate " + LazyTask + ", interaction gate " + LazyUse + "), " + LazyDirty + " by dirty page, left " + Pending
                + " (already new-frame " + LazyAlready + ", rewritten after the slide " + LazyRewritten + ", gone " + LazyGone + "; slack ticks " + LazySlackTicks + ", no-slack ticks " + LazyNoSlackTicks + ")";
        }

        // recorded holders as (holder identity, x, z) for the self-check: equal sets = equal shifts
        public List<string> RecordedKeys()
        {
            List<string> l = new List<string>();
            foreach (Rec r in mRec) l.Add(System.Runtime.CompilerServices.RuntimeHelpers.GetHashCode(r.L.H ?? (object)"") + "/" + (r.L.F != null ? r.L.F.Name : "") + "/" + r.L.I + "/" + r.X + "/" + r.Z);
            l.Sort(StringComparer.Ordinal);
            return l;
        }

        public string Line()
        {
            return "objects " + Objects + " (roots " + Roots + ", statics read " + StaticFields + " in " + StaticTypes + " types, unread " + UnreadFields + " in " + UnreadTypes
                + " types, skipped by type " + SkippedStatics + ", uninitialized " + UninitFields + " in " + UninitTypes + (LateInits > 0 ? " types, initialized after the census " + LateInits : "")
                + " types), fields " + Fields + ", in the window " + InWindow + " (shift " + Count(Kind.Shift) + ", leave " + Count(Kind.Leave) + ", derived " + Count(Kind.Derived) + ", refuse " + Count(Kind.Refuse)
                + ", unclassified " + Count(Kind.Unclassified) + " in " + Keys(Kind.Unclassified) + " fields), moved " + Moved + ", skipped " + Skipped + ", mismatches " + Mismatches
                + ", errors " + Errors + (DepthCut > 0 ? ", depth cut " + DepthCut : "") + (Truncated ? ", TRUNCATED" : "") + ", " + Ms + " ms in " + Slices + " slices (max " + MaxSliceMs + " ms)"
                + (Record ? ", recorded shift holders " + mRec.Count : "") + ", rekey " + Count(Kind.Rekey) + " keys in " + mColls.Count + " collections, re-keyed " + Rekeyed;
        }

        // the census rows, most hits first
        public List<Row> Sorted()
        {
            List<Row> l = new List<Row>(Rows.Values);
            l.Sort(delegate(Row a, Row b) { int c = b.Hits.CompareTo(a.Hits); return c != 0 ? c : string.CompareOrdinal(a.Key, b.Key); });
            return l;
        }
    }
}
