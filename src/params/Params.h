#pragma once
// Positions of the parameters in the registry. They may move between versions: only the
// identifiers are stored.
namespace houle::P
{
enum : int { MasterVolume, GlobalCount };

enum Env : int { EnvAttack, EnvHold, EnvDecay, EnvSustain, EnvRelease, EnvParams };
constexpr int numEnvs = 1;
constexpr int envBase = GlobalCount;
constexpr int env (int e, int p) { return envBase + e * EnvParams + p; }

constexpr int Count = envBase + numEnvs * EnvParams;
}
