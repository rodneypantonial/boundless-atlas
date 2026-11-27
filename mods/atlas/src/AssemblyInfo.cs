using System.Reflection;
using Sims3.SimIFace;

// EA's TuningControl.TuneAssemblies skips every assembly without this attribute [verified, decompiled
// Sims3GameplaySystems TuningControl.TuneAssemblies: GetCustomAttributes(typeof(TunableAttribute)).Length == 0 ->
// continue]. Tuning is what touches Instantiator.kInstantiator and runs its static constructor, so up to 0.3.21 the
// Atlas script half never started (docs/052 §4.3). tools/build-mod.ts refuses to build without this line.
[assembly: Tunable]
[assembly: AssemblyTitle("AtlasMod")]
