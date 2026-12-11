#pragma once

#ifdef _DEBUG
namespace ExtrasDebug {
struct Result;

namespace Commands {
[[nodiscard]] Result simulateCallVolume(const QStringList &args);
[[nodiscard]] Result simulateBotProfile(const QStringList &args);
} // namespace Commands
} // namespace ExtrasDebug
#endif // _DEBUG
