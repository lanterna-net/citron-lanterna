// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Lanterna account on Android: what lanterna_controller.cpp and main.cpp do on the desktop.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <fmt/chrono.h>
#include <fmt/format.h>
#include <jni.h>
#include <nlohmann/json.hpp>

#include "common/android/android_common.h"
#include "common/lanterna_account.h"
#include "common/lanterna_avatar.h"
#include "common/lanterna_friends.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/file_sys/control_metadata.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/hle/service/acc/profile_manager.h"
#include "core/hle/service/friend/friend.h"
#include "jni/native.h"
#include "web_service/lanterna_api.h"

namespace Api = WebService::LanternaApi;
namespace Account = Common::LanternaAccount;
namespace Friends = Common::LanternaFriends;
using Clock = std::chrono::steady_clock;

namespace {

constexpr auto TickInterval = std::chrono::seconds{5};
constexpr auto FriendsInterval = std::chrono::seconds{20};
constexpr auto HistoryInterval = std::chrono::minutes{5};
constexpr u64 FirstGameTitleId = 0x0100000000010000ULL; // below it: system applets

std::mutex friends_mutex;
Api::FriendList friend_list;
std::atomic<bool> visible{false};

void RefreshFriends() {
    auto fetched = Api::GetFriends();
    if (!fetched.ok) {
        return;
    }
    std::vector<Friends::Entry> cache;
    cache.reserve(fetched.friends.size());
    for (const auto& entry : fetched.friends) {
        cache.push_back({entry.pid, entry.name, entry.presence_status, entry.app_field,
                         Api::Base64Decode(entry.image_base64),
                         std::strtoull(entry.account_hex.c_str(), nullptr, 16), entry.is_console});
    }
    Friends::Set(std::move(cache));
    Service::Friend::NotifyFriendsListUpdated();

    std::scoped_lock lock{friends_mutex};
    friend_list = std::move(fetched);
}

// Shows the account's name and picture as the console profile.
void ApplyProfile() {
    const std::string name = Account::GetUsername();
    auto& profiles = EmulationSession::GetInstance().System().GetProfileManager();
    const auto uuid = profiles.GetLastOpenedUser();
    Service::Account::ProfileBase profile{};
    if (!name.empty() && uuid.IsValid() && profiles.GetProfileBase(uuid, profile)) {
        profile.username.fill('\0');
        std::copy_n(name.begin(), std::min(name.size(), profile.username.size() - 1),
                    profile.username.begin());
        profiles.SetProfileBase(uuid, profile);
        profiles.WriteUserSaveFile();
    }
    Common::LanternaAvatar::SetSelfJPEGBase64(Api::GetAvatarByPid(Account::GetPid()));
}

struct PlaySession {
    u64 title_id{};
    std::string name;
    std::string icon_base64;
    Clock::duration played{};
    std::optional<u64> seconds_before; // what the account already had for this game
};

// The game on screen; a default PlaySession when there is none.
PlaySession CurrentGame(u64 known_title_id) {
    auto& session = EmulationSession::GetInstance();
    const auto lock = session.AcquireSessionLock();
    if (!session.IsRunning() || session.IsShuttingDown()) {
        return {};
    }
    auto& system = session.System();
    PlaySession game{.title_id = system.GetApplicationProcessProgramID()};
    if (game.title_id < FirstGameTitleId) {
        return {};
    }
    if (game.title_id == known_title_id) {
        return game;
    }
    const FileSys::PatchManager pm{game.title_id, system.GetFileSystemController(),
                                   system.GetContentProvider()};
    const auto [nacp, icon] = pm.GetControlMetadata();
    if (nacp) {
        game.name = nacp->GetApplicationName();
    }
    if (icon) {
        game.icon_base64 = Api::Base64Encode(icon->ReadAllBytes());
    }
    return game;
}

void PushHistory(PlaySession& game) {
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(game.played).count();
    if (game.title_id == 0 || seconds <= 0 || !Account::IsLinked()) {
        return;
    }
    // The server keeps the highest total it is given, so this session is added to the account's.
    if (!game.seconds_before) {
        const auto history = Api::GetHistory();
        if (!history.ok) {
            return;
        }
        game.seconds_before = 0;
        for (const auto& entry : history.entries) {
            if (std::strtoull(entry.title_id.c_str(), nullptr, 16) == game.title_id) {
                game.seconds_before = entry.seconds;
            }
        }
    }
    Api::SyncHistory({{
        .title_id = fmt::format("{:016X}", game.title_id),
        .name = game.name,
        .seconds = *game.seconds_before + static_cast<u64>(seconds),
        .last_played = fmt::format("{:%Y-%m-%dT%H:%M:%SZ}", fmt::gmtime(std::time(nullptr))),
        .icon_base64 = game.icon_base64,
    }});
}

void SyncLoop() {
    Friends::SetNameResolver(&Api::GetNameByPid);
    Friends::SetLocalStatus(Friends::PresenceOnline);
    if (Account::IsLinked()) {
        ApplyProfile();
    }

    PlaySession game;
    auto last_tick = Clock::now();
    auto last_history = last_tick;
    auto last_friends = last_tick - FriendsInterval;
    while (true) {
        const auto now = Clock::now();
        if (game.title_id != 0 && !EmulationSession::GetInstance().IsPaused()) {
            game.played += now - last_tick;
        }
        last_tick = now;

        auto current = CurrentGame(game.title_id);
        const bool game_changed = current.title_id != game.title_id;
        if (game_changed) {
            PushHistory(game);
            game = std::move(current);
            last_history = now;
            Friends::SetLocalStatus(game.title_id != 0 ? Friends::PresenceOnlinePlay
                                                       : Friends::PresenceOnline);
        } else if (now - last_history >= HistoryInterval) {
            // Android may kill the app at any time; don't lose more than this.
            PushHistory(game);
            last_history = now;
        }

        // Off screen nothing is published, so the server shows the player as gone after a while.
        if (Account::IsLinked() && visible) {
            s32 status{};
            std::string app_field;
            if (Friends::TakeLocalPresenceForPublish(status, app_field) || game_changed) {
                Api::PushPresence(
                    Friends::GetLocalStatus(), Friends::GetLocalAppField(),
                    game.title_id != 0 ? fmt::format("{:016X}", game.title_id) : std::string{},
                    game.name);
            }
            if (now - last_friends >= FriendsInterval) {
                RefreshFriends();
                last_friends = now;
            }
        }
        std::this_thread::sleep_for(TickInterval);
    }
}

nlohmann::json ToJson(const std::vector<Api::Friend>& people) {
    auto out = nlohmann::json::array();
    for (const auto& person : people) {
        out.push_back({{"pid", person.pid},
                       {"name", person.name},
                       {"status", person.presence_status},
                       {"game", person.app_name},
                       {"image", person.image_base64}});
    }
    return out;
}

// The list is fetched again so the screen shows the change at once.
jboolean Finish(const std::string& error) {
    if (!error.empty()) {
        LOG_WARNING(Frontend, "Lanterna: {}", error);
        return JNI_FALSE;
    }
    RefreshFriends();
    return JNI_TRUE;
}

} // Anonymous namespace

extern "C" {

void Java_org_citron_citron_1emu_utils_Lanterna_startSync(JNIEnv* env, jobject instance) {
    static std::once_flag started;
    std::call_once(started, [] { std::thread{SyncLoop}.detach(); });
}

void Java_org_citron_citron_1emu_utils_Lanterna_setVisible(JNIEnv* env, jobject instance,
                                                           jboolean jvisible) {
    visible = jvisible;
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_isLinked(JNIEnv* env, jobject instance) {
    return Account::IsLinked();
}

jstring Java_org_citron_citron_1emu_utils_Lanterna_getUsername(JNIEnv* env, jobject instance) {
    return Common::Android::ToJString(env, Account::GetUsername());
}

jstring Java_org_citron_citron_1emu_utils_Lanterna_getFriendCode(JNIEnv* env, jobject instance) {
    return Common::Android::ToJString(env, Account::GetFriendCode());
}

// Answers with the HTTP status: 200 when signed in, 0 when the server could not be reached.
jint Java_org_citron_citron_1emu_utils_Lanterna_signIn(JNIEnv* env, jobject instance,
                                                       jstring jemail, jstring jpassword) {
    const auto result = Api::SignInWithPassword(Common::Android::GetJString(env, jemail),
                                                Common::Android::GetJString(env, jpassword));
    if (!result.ok) {
        return result.status == 200 ? -1 : result.status;
    }
    Account::Save(result.pid, result.username, result.friend_code, result.token);
    Friends::SetLocalStatus(Friends::PresenceOnline);
    ApplyProfile();
    RefreshFriends();
    return result.status;
}

void Java_org_citron_citron_1emu_utils_Lanterna_signOut(JNIEnv* env, jobject instance) {
    Account::Clear();
    Friends::Set({});
    Common::LanternaAvatar::SetSelfJPEGBase64({});
    std::scoped_lock lock{friends_mutex};
    friend_list = {};
}

jstring Java_org_citron_citron_1emu_utils_Lanterna_getFriends(JNIEnv* env, jobject instance) {
    std::scoped_lock lock{friends_mutex};
    const nlohmann::json out{{"friends", ToJson(friend_list.friends)},
                             {"requests", ToJson(friend_list.requests)}};
    return Common::Android::ToJString(
        env, out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_isReachable(JNIEnv* env, jobject instance) {
    return Api::PingBackend().has_value();
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_addFriend(JNIEnv* env, jobject instance,
                                                              jstring jcode) {
    return Finish(Api::AddFriendByCode(Common::Android::GetJString(env, jcode)));
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_acceptFriend(JNIEnv* env, jobject instance,
                                                                 jlong pid) {
    return Finish(Api::AcceptFriend(static_cast<u64>(pid)));
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_declineFriend(JNIEnv* env, jobject instance,
                                                                  jlong pid) {
    return Finish(Api::DeclineFriend(static_cast<u64>(pid)));
}

jboolean Java_org_citron_citron_1emu_utils_Lanterna_removeFriend(JNIEnv* env, jobject instance,
                                                                 jlong pid) {
    return Finish(Api::RemoveFriend(static_cast<u64>(pid)));
}

} // extern "C"
