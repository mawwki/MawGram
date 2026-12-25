#pragma once

#include "mtproto/mtproto_proxy_data.h"

#include <QtCore/QString>

#include <functional>

namespace Extera::MtProxy {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool FallbackActive();
[[nodiscard]] int WorkingCount();
[[nodiscard]] int TotalCount();
[[nodiscard]] QString StatusText();
[[nodiscard]] MTP::ProxyData BestProxy();

void Start();
void Stop();
void SetEnabled(bool enabled);

void Refresh(std::function<void()> done = nullptr);
void ActivateBest();
void ActivateFallback();
void DeactivateFallback();

[[nodiscard]] bool FrameworkActive();

} // namespace Extera::MtProxy
