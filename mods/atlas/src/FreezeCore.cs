// Pure parts of the frozen left-behind Sim hold (docs/022 §11.2 rule R, §11.3 H3 and H5): tick arithmetic, the release
// rules for held alarms, the stored-time shift, the per-field list and the rate limiter. No game types, so
// tools/selftest/freeze checks this file offline.
//
// Units of TS3W.exe's sim clock [verified, SimClock.ConvertToTicks]: 1 day = 54000 ticks, 1 hour = 2250, 1 minute = 37.5.
using System;
using System.Collections.Generic;

namespace Atlas
{
    public static class FreezeCore
    {
        public const long kTicksPerDay = 54000, kTicksPerHour = 2250;
        public const double kTicksPerMinute = 37.5;

        // Rule R of §11.2 for one held timer. R1 = repeating with a period of whole days (or weeks): forward by whole
        // periods until it lies in the future, not run. R2 = any other timer: deadline + H. R3 = a one-shot set to an hour
        // of day (callback on the closed H5 list): deadline + H rounded up to whole days.
        public const int kR1 = 1, kR2 = 2, kR3 = 3;

        public static int Classify(bool repeating, long periodTicks, bool hourOfDayCallback)
        {
            if (repeating && periodTicks > 0 && periodTicks % kTicksPerDay == 0) return kR1;
            if (!repeating && hourOfDayCallback) return kR3;
            return kR2;
        }

        // H rounded up to whole days; 0 for H <= 0
        public static long WholeDays(long h) { return h <= 0 ? 0 : (h + kTicksPerDay - 1) / kTicksPerDay * kTicksPerDay; }

        public static long NewDeadline(int rule, long deadline, long periodTicks, long now, long h)
        {
            if (h <= 0) return deadline;
            if (rule == kR3) return deadline + WholeDays(h);
            if (rule == kR1)
            {
                if (deadline >= now) return deadline;  // still ahead: keeps hour and weekday
                long k = (now - deadline + periodTicks - 1) / periodTicks;  // EA's arithmetic of InternalFixLoadAlarms, ceil
                return deadline + k * periodTicks;
            }
            return deadline + h;
        }

        // NewDeadline, except an aging-state alarm (birthday, age-up messages) that fell due inside the held window
        // (deadline <= now): it is not shifted and fires at the release (docs/042 §5.1, the vanilla trip's behaviour)
        public static long ReleaseDeadline(int rule, long deadline, long periodTicks, long now, long h, bool aging)
        {
            if (aging && h > 0 && deadline <= now) return now;
            return NewDeadline(rule, deadline, periodTicks, now, h);
        }

        // Stored times (H3). kind: D = DateAndTime ticks, T = long ticks, M = float sim minutes, H = float sim hours.
        // An unset stamp (0, float.MinValue, not finite) stays unset.
        public static long ShiftTicks(long ticks, long h, bool wholeDays)
        {
            if (ticks == 0 || h <= 0) return ticks;
            return ticks + (wholeDays ? WholeDays(h) : h);
        }

        public static float ShiftFloat(float v, char kind, long h, bool wholeDays)
        {
            if (v == 0f || v == float.MinValue || float.IsNaN(v) || float.IsInfinity(v) || h <= 0) return v;
            long d = wholeDays ? WholeDays(h) : h;
            double unit = kind == 'H' ? kTicksPerHour : kTicksPerMinute;
            return (float)(v + d / unit);
        }

        // Tolerance of a float stamp after one shift: the float's own step at that size plus the double-to-float rounding.
        public static bool FloatClose(float want, float got)
        {
            if (want == got) return true;
            double tol = Math.Max(1e-4, Math.Abs((double)want) * 2.5e-7);
            return Math.Abs((double)want - got) <= tol;
        }

        // H3 per-field list (99 "shift" fields of the static pass; 96 here, see kSkipped): "Type|field|kind|mode". Type is the
        // simple name of the declaring type (nested records by their own name); mode "days" = whole days (§11.3 H3: occupation
        // level start, private-eye job day, and the world-tied dates that move with their R3 alarms).
        public static readonly string[] kFields = {
            "Sim|WhenArrivedOnLot|D|exact", "Sim|mStartedSleepingTime|D|exact", "Sim|mHauntingTimeout|D|exact",
            "Sim|LastVisitedSomeone|D|exact", "Sim|LastHadTeenMoodSwing|D|exact",
            "Sim|LastHadTeenMoodSwingCheck|D|exact", "Sim|LastAutonomousVisitDate|D|exact", "Sim|LastSipTime|D|exact",
            "Sim|mWhenArrivedInRoom|M|exact", "Sim|mWhenArrivedInsideOrOutside|M|exact",
            "Sim|mTimeOfLastUserDirectedAction|H|exact", "Sim|mLastPlayerDirectedClothingChange|D|exact",
            "GroupTalk|LastTalkTime|D|exact", "GroupTalk|LastResponseTime|D|exact", "SimUpdate|mLastTime|M|exact",
            "SimRoutingComponent|mIgnoreAllObstaclesStartTime|D|exact",
            "SimRoutingComponent|mPushImmunityStartTime|D|exact", "LookAtManager|mEnvironmentLookAtStarted|M|exact",
            "LookAtManager|mWhenStoppedEnvironmentLookAt|M|exact",
            "SimDescription|LastMakeoverReceivedUserDirected|D|exact", "SimDescription|LastTimeWaxed|D|exact",
            "Autonomy|mTimeInteractionQueueBecameEmpty|D|exact", "Autonomy|mLastTime|M|exact",
            "Autonomy|mTimeLastUpdatedTraitToDisplay|H|exact", "BuffInstance|mStartTime|T|exact",
            "BuffInstanceAlienBoostDrain|LastTimeUpdated|D|exact", "BuffInstanceSuntan|TimeAcquired|D|exact",
            "BuffInstanceMalePregnancy|TimeAcquired|D|exact", "BuffInstanceMalePregnancy|LastTimeUpdated|D|exact",
            "BuffInstanceGaspingForAir|mTargetIdleTickCount|T|exact", "HealthManager|mVaccinationDate|D|exact",
            "HealthManager|mAllergyShotDate|D|exact", "HealthManager|mSickDate|D|exact",
            "HealthManager|mAllergyDate|D|exact", "LifeEvent|mTimestamp|D|exact",
            "LifeEventManager|mTimeOfLastProcess|D|exact", "LifeEventManager|mTimeOfDeath|D|exact",
            "PetManager|LastStartleTime|D|exact", "PetManager|TimeLastFedScrap|D|exact",
            "CatManager|LastAutonomousWakeUpSimTime|D|exact", "DogManager|LastAutonomousWakeUpSimTime|D|exact",
            "HorseManager|mFoalAwayFromMotherStartTime|D|exact",
            "PetReinforcementManager|mLastTimeDisplayedEffect|D|exact", "ReinforcementEvent|WhenAdded|D|exact",
            "Pregnancy|mTimeMoodSampled|D|exact", "Pregnancy|mTvStartTime|D|exact",
            "Pregnancy|mStereoStartTime|D|exact", "TraitManager|LastTimeHackIntoClubListings|D|exact",
            "StolenObject|mTimeStolen|D|exact", "OccultImaginaryFriend|mLastCheckedIsInteractingWithOwner|D|exact",
            "OccultRobot|mLastTimeSelfDiagnoseRun|D|exact", "OccultUnicorn|PreviousIgnitedFireTime|D|exact",
            "Occupation|mDateHired|D|exact", "Occupation|mWhenCurLevelStarted|D|days",
            "Occupation|mUnpaidTimeOffCooldownTimeStamp|D|exact", "Occupation|mLastTimeRandomJobsWereSpawned|D|exact",
            "Career|LastTimeCalculated|D|exact", "Career|mTimeStartedWork|D|exact",
            "Career|LastTimeDemandedRaise|D|exact", "CareerManager|mLastAutographSession|D|exact",
            "Medical|mLastFollowupTime|D|exact", "Medical|mLastExperimentalTime|D|exact",
            "ReactionRecord|mReactionTime|D|exact", "ReviewedRabbitHole|TimeOfEvent|D|exact",
            "School|mLastCheatedHomeworkCheck|M|exact", "ArtAppraiserCareer|mLatestScanTime|D|exact",
            "JobCreationSpec|mStartTime|D|days", "AcademicCareer|mLastUIUpdate|M|exact",
            "Daycare|mLicenseRevokedDateAndTime|D|exact", "DaycareChildManager|GiftFromFamilyTimestamp|D|exact",
            "ToddlerDaycareChildMonitor|mTimeLastCaredFor|D|exact", "PrivateEye|mJobSelectionDay|D|days",
            "RenovationCreationSpec|mExpireDate|D|days", "MakeoverCreationSpec|mExpireDate|D|days",
            "FireFightingJob|mStartTime|D|exact", "ArcadeMachineSkill|mGameplayStartTime|D|exact",
            "InfluenceSkillNerd|mGameplayStartTime|D|exact", "SubjectRecord|mLastCaptured|D|exact",
            "FutureSkill|LastTimeInspect|D|exact", "CustomDrinkData|mTimeWhenAvailable|D|exact",
            "SocialNetworkingSkill|mNoPostTickCount|T|exact", "Opportunity|mStartTime|D|days",
            "Opportunity|mTimeoutTime|D|days", "Opportunity|mLossTime|D|exact",
            "OpportunityExportInfo|ExpirationTime|D|exact", "DreamsAndPromisesManager|mLastUpdateTime|M|exact",
            "SocialComponent|LastInteractionFinishedWhen|D|exact", "SocialComponent|mWhenInvitedOver|D|exact",
            "CelebrityManager|mCelebrityGossipCooldownStart|D|exact", "CelebrityManager|mLastTrackedBarVisit|D|exact",
            "ImpressAttempt|Timestamp|D|exact", "Punishment|mLastTimeDecayedTroublePoints|D|exact",
            "Punishment|mLastScoldTime|D|exact", "Punishment|LastScoldTimeFromPrank|D|exact",
            "DeviantBehaviorInstance|ExpirationTime|D|exact", "SleepDreamManager|mDreamStartTime|D|exact",
        };

        // Pair fields (row 8): every relationship of the held Sim, + H at release.
        public static readonly string[] kPairFields = {
            "Relationship|mWhenLastTalked|D|exact", "Relationship|mWhenAllowedToStayOverSimA|D|exact",
            "Relationship|mWhenAllowedToStayOverSimB|D|exact", "Relationship|mWhenStartedBeingZero|D|exact",
            "Relationship|WhenLastGreeted|D|exact", "Relationship|WhenLastTriedToDispelRumor|D|exact",
            "Relationship|WhenLastTriedToAskAutograph|D|exact", "Relationship|WhenLastHadBadDate|D|exact",
            "LongTermRelationship|mWhenStateStarted|D|exact", "LongTermRelationship|mSimAWasBetrayed|D|exact",
            "LongTermRelationship|mSimBWasBetrayed|D|exact",
            "RomanceVisibilityState|mWhenLastDecayedRomanceVisibility|D|exact",
            "RomanceVisibilityState|mWhenLastAccusedOfBetrayal|D|exact", "RomanceVisibilityState|mStartTime|D|exact",
        };

        // Shift rows of the static pass that are not moved, with the reason (the selftest checks the count against the TSV).
        public static readonly string[] kSkipped = {
            "SkillManager.mLastInfluenceEffectTime: a real-time stopwatch value, not the sim clock",
            "Household.LastChildFieldTripRequestDate: a household field shared with members who were not held",
            "Household.LastTeenFieldTripRequestDate: a household field shared with members who were not held",
        };

        // H5: one-shot hour-of-day timers by callback (declaring type simple name . method). R3 at release.
        public static readonly string[] kHourOfDayCallbacks = {
            "Gig.ShowGigNotificationTns", "Gig.ShowGigReminderTns", "Gig.ShowGigLateTns",       // PerformanceCareer 1968, 1969, 1971
            "PerformanceCareer.PushToGigLocation", "PerformanceCareer.ForceStartGig",           // 1972, 1973
            "SteadyGigNotificationHelper.AlarmCallback",                                         // PerformanceCareer 3123
            "SingagramSpawner.Spawn",                                                            // SingerCareer 137
            "AttractionNPCBehaviorController.AttractionDateAlarm", "AttractionNPCBehaviorController.AttractionGiftAlarm",
            "AttractionNPCBehaviorController.AttractionLoveLetterAlarm",                         // 128, 179, 217
            "LawEnforcement.BeeperEventHandler", "Sim.PlaceOpportunityCall", "Gig.PrepareVenueForShow", // hand-computed hours
        };

        // H4: event ids a held Sim's listeners still hear (integrity: a dead or deleted target ends B's opportunity or wish).
        public static readonly string[] kIntegrityEvents = {
            "kEventObjectDisposed", "kSimDescriptionDisposed", "kSimDied", "kSimInstantiated", "kChildTakenBySocialWorker",
            "kDnPSubjectDestroyed", "kDnPRetestVisibleNodes",
        };

        public static bool IsHourOfDay(string typeName, string method)
        {
            string k = typeName + "." + method;
            for (int i = 0; i < kHourOfDayCallbacks.Length; i++) if (kHourOfDayCallbacks[i] == k) return true;
            return false;
        }

        public struct FieldRow { public string Type, Field; public char Kind; public bool Days; }

        public static List<FieldRow> Parse(string[] rows)
        {
            List<FieldRow> r = new List<FieldRow>(rows.Length);
            foreach (string s in rows)
            {
                string[] p = s.Split('|');
                if (p.Length != 4 || p[2].Length != 1 || "DTMH".IndexOf(p[2][0]) < 0 || (p[3] != "exact" && p[3] != "days"))
                    throw new FormatException("bad field row " + s);
                FieldRow f; f.Type = p[0]; f.Field = p[1]; f.Kind = p[2][0]; f.Days = p[3] == "days";
                r.Add(f);
            }
            return r;
        }

        // P-d: items leave lists for one call and go back at their index (Unhide in reverse order). Pure, tested offline.
        public class HideToken { public List<System.Collections.IList> Lists = new List<System.Collections.IList>(); public List<int> Index = new List<int>(); public List<object> Item = new List<object>(); }

        public static HideToken Hide(IEnumerable<System.Collections.IList> lists, IEnumerable<object> items)
        {
            HideToken t = new HideToken();
            foreach (object it in items)
                foreach (System.Collections.IList l in lists)
                {
                    if (l == null) continue;
                    int i = l.IndexOf(it);
                    if (i < 0) continue;
                    l.RemoveAt(i);
                    t.Lists.Add(l); t.Index.Add(i); t.Item.Add(it);
                }
            return t;
        }

        // owns(list, item): the item's household still owns that list (the call moved it elsewhere: it is not put back)
        public delegate bool Owns(System.Collections.IList list, object item);

        // returns how many items were not put back because owns said no
        public static int Unhide(HideToken t, Owns owns)
        {
            if (t == null) return 0;
            int skipped = 0;
            for (int k = t.Lists.Count - 1; k >= 0; k--)
            {
                System.Collections.IList l = t.Lists[k];
                if (l.Contains(t.Item[k])) continue;
                if (owns != null && !owns(l, t.Item[k])) { skipped++; continue; }
                l.Insert(Math.Min(t.Index[k], l.Count), t.Item[k]);
            }
            return skipped;
        }

        // Which held Sim owns an object (timer owner, callback target, listener)? Owner fields only: a field named like
        // the object's own Sim (OwnerDescription, SimDescription, Actor, Owner, Sim, ...) or the closure's this, and
        // container fields whose type the caller follows (occupation, occult). A second-party field (Boss, coworkers,
        // SimDescriptionA/B, targets) never counts, so B's career with Boss = A stays live while A is held.
        // ident(o, out id): true when o is a terminal (a Sim or description: id = its held id or 0; a world object: 0).
        public delegate bool Ident(object o, out ulong id);
        public delegate bool Follow(Type t);

        static readonly string[] kOwnerNames = { "OwnerDescription", "mOwnerDescription", "SimDescription", "mSimDescription", "mSimDesc",
            "Sim", "mSim", "Actor", "mActor", "Owner", "mOwner", "mOwningSim", "OwningSim", "AlarmOwner", "<>4__this" };

        public static bool IsOwnerField(string name) { return Array.IndexOf(kOwnerNames, name) >= 0; }

        public static ulong Owner(object o, Ident ident, Follow follow, Dictionary<Type, System.Reflection.FieldInfo[]> cache, int depth)
        {
            if (o == null || depth > 3) return 0;
            ulong id;
            if (ident(o, out id)) return id;
            Type t = o.GetType();
            if (t.IsPrimitive || o is string) return 0;
            System.Reflection.FieldInfo[] fs;
            if (!cache.TryGetValue(t, out fs))
            {
                List<System.Reflection.FieldInfo> l = new List<System.Reflection.FieldInfo>();
                for (Type c = t; c != null && c != typeof(object); c = c.BaseType)
                    foreach (System.Reflection.FieldInfo f in c.GetFields(System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public
                        | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.DeclaredOnly))
                        if (!f.FieldType.IsValueType && f.FieldType != typeof(string) && (IsOwnerField(f.Name) || follow(f.FieldType)))
                        {
                            if (IsOwnerField(f.Name)) l.Insert(0, f); else l.Add(f);  // owner fields first
                        }
                cache[t] = fs = l.ToArray();
            }
            foreach (System.Reflection.FieldInfo f in fs)
            {
                object v;
                try { v = f.GetValue(o); } catch (Exception) { continue; }
                if (v == null) continue;
                if (IsOwnerField(f.Name) && ident(v, out id)) return id;  // the object's own Sim decides, held or not
                id = Owner(v, ident, follow, cache, depth + 1);
                if (id != 0) return id;
            }
            return 0;
        }

        // Decay pass (row 8): held keys leave a symmetric pair table for one call. A held key's own row is swapped for an empty
        // one (same dictionary slot, so no reorder) and the key leaves each partner's row; PutBack restores both.
        public class PullToken<K, V>
        {
            public List<K> RowKey = new List<K>(); public List<Dictionary<K, V>> Row = new List<Dictionary<K, V>>();
            public List<Dictionary<K, V>> OutOf = new List<Dictionary<K, V>>(); public List<K> OutKey = new List<K>(); public List<V> OutVal = new List<V>();
        }

        public static PullToken<K, V> PullOut<K, V>(Dictionary<K, Dictionary<K, V>> all, Predicate<K> held)
        {
            PullToken<K, V> t = new PullToken<K, V>();
            foreach (K d in new List<K>(all.Keys))
            {
                if (!held(d)) continue;
                Dictionary<K, V> row = all[d];
                t.RowKey.Add(d); t.Row.Add(row);
                all[d] = new Dictionary<K, V>();
                if (row == null) continue;
                foreach (K o in row.Keys)
                {
                    Dictionary<K, V> other;
                    if (!all.TryGetValue(o, out other) || other == null || !other.ContainsKey(d)) continue;
                    t.OutOf.Add(other); t.OutKey.Add(d); t.OutVal.Add(other[d]);
                    other.Remove(d);
                }
            }
            return t;
        }

        public static void PutBack<K, V>(Dictionary<K, Dictionary<K, V>> all, PullToken<K, V> t)
        {
            for (int i = t.OutOf.Count - 1; i >= 0; i--) if (!t.OutOf[i].ContainsKey(t.OutKey[i])) t.OutOf[i][t.OutKey[i]] = t.OutVal[i];
            for (int i = 0; i < t.RowKey.Count; i++) all[t.RowKey[i]] = t.Row[i];
        }

        // First n lines per key, then only a count (Rodney's log rule 2026-11-26). Summary() lists the suppressed counts.
        public class Limiter
        {
            readonly int mFirst;
            readonly Dictionary<string, int> mSeen = new Dictionary<string, int>();
            public Limiter(int first) { mFirst = first; }
            public bool Allow(string key)
            {
                int n; mSeen.TryGetValue(key, out n); mSeen[key] = n + 1;
                return n < mFirst;
            }
            public string Summary()
            {
                List<string> s = new List<string>();
                foreach (KeyValuePair<string, int> kv in mSeen) if (kv.Value > mFirst) s.Add(kv.Key + " +" + (kv.Value - mFirst));
                s.Sort(StringComparer.Ordinal);
                return s.Count == 0 ? "none" : string.Join(", ", s.ToArray());
            }
            public void Reset() { mSeen.Clear(); }
        }
    }
}
