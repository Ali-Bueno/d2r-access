#pragma once

#include <string_view>

namespace D2RAccess::LoaderNotifications {

// D2RCore 1.4.1-beta: notification center layout binding at RVA 0x3C5710.
inline constexpr std::string_view Panel = "D2RLoaderNotificationCenterPanel";
inline constexpr std::string_view RowPrefix = "D2RLoaderNotificationRow";
inline constexpr std::string_view Close = "NotificationCloseButton";
inline constexpr std::string_view Detail[] = {"NotificationDetailSeverity", "NotificationDetailTitle", "NotificationDetailText"};
inline constexpr std::string_view Empty = "D2RLoaderNotificationEmptyState";

}
