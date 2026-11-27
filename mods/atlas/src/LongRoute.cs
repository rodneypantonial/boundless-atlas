// Long routes, script half of the LR-5 guard's NPC set (docs/046 §4.9, G-654; native half native/atlas/longroute.cpp).
// Only with [LongRoute] Guard=1 (atlas.asi registers internal-call group 13 then): every instantiated Sim that is not of
// household scope (Rebase.HouseholdScope: household, selected and unknown-scope Sims count as household) goes into the
// set by its ObjectGuid; the guard refuses a plan with only far goals for those followers alone. Pushed on every tick
// whose selected Sim, active household or household size changed, and at least every 500 ms of real time while the sim
// runs; the native half ignores a set older than 2 s (a paused or stopped script half: every follower passes).
// Household rule: a Sim joining the household drops out at the next tick boundary (the change test runs every tick).
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using Sims3.Gameplay;
using Sims3.Gameplay.Actors;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.SimIFace;

namespace Atlas
{
    public static class LongRouteNative
    {
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int GuardOn();
        [MethodImpl(MethodImplOptions.InternalCall)] public static extern int NpcSet(ulong[] ids, int n);
    }

    public class LongRouteTask : Task
    {
        const int kPushMs = 500;
        static LongRouteTask sInstance;
        bool mRunning = true;
        ulong mSig;
        int mPushedAt, mFaults;
        ulong[] mIds = new ulong[64];

        public static void Start()
        {
            Halt();
            if (!AtlasNative.Decided("longroute", AtlasNative.kLongRoute, Start)) return;  // not known yet (docs/031 §16.2): retried
            if (!AtlasNative.Has(AtlasNative.kLongRoute)) return;  // never call a missing internal call (AtlasNative.cs)
            try { if (LongRouteNative.GuardOn() != 1) return; } catch (Exception) { return; }
            sInstance = new LongRouteTask();
            Simulator.AddObject(sInstance);
        }

        public static void Halt()
        {
            if (sInstance == null) return;
            sInstance.mRunning = false;
            sInstance = null;
            try { LongRouteNative.NpcSet(new ulong[0], 0); } catch (Exception) { }  // world quit clears it natively too
        }

        // selected Sim, active household and its size: any change pushes at once
        static ulong Signature()
        {
            Household h = Household.ActiveHousehold;
            Sim sel = PlumbBob.SelectedActor;
            ulong s = h != null ? h.HouseholdId * 31 + (ulong)h.NumMembers : 1;
            return s * 1000003 + (sel != null ? sel.ObjectId.Value : 7);
        }

        void Push()
        {
            int n = 0;
            foreach (Sim s in Sims3.Gameplay.Queries.GetObjects<Sim>())
            {
                if (Rebase.HouseholdScope(s)) continue;
                if (n == mIds.Length) Array.Resize(ref mIds, n * 2);
                mIds[n++] = s.ObjectId.Value;
            }
            LongRouteNative.NpcSet(mIds, n);
        }

        public override void Simulate()
        {
            while (mRunning)
            {
                try
                {
                    ulong sig = Signature();
                    int now = System.Environment.TickCount;
                    if (sig != mSig || now - mPushedAt >= kPushMs) { Push(); mSig = sig; mPushedAt = now; }
                }
                catch (Exception)
                {
                    if (++mFaults > 10) { mRunning = false; break; }  // the native set goes stale in 2 s: every follower passes
                }
                Simulator.Sleep(1);
            }
            Simulator.DestroyObject(ObjectId);
        }
    }
}
