#pragma once

#include <QtCore/QString>

namespace Extera::WsProxy {

[[nodiscard]] bool Available();
[[nodiscard]] bool Enabled();
[[nodiscard]] QString StatusText();
[[nodiscard]] QString AutoSummary();
[[nodiscard]] bool Ready();
void Start();
void Stop();
void SetEnabled(bool enabled);
void Restart();
void ForceRepair();

} // namespace Extera::WsProxy
