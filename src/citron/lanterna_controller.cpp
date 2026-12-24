// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdlib>
#include <thread>
#include <utility>

#include <QByteArray>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QUrl>

#include <fmt/format.h>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/lanterna_account.h"
#include "common/lanterna_friends.h"
#include "core/core.h"
#include "core/hle/service/friend/friend.h"
#include "core/file_sys/control_metadata.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/hle/service/acc/profile_manager.h"
#include "common/lanterna_compatible_titles.h"
#include "citron/lanterna_chat_client.h"
#include "citron/lanterna_controller.h"
#include "citron/lanterna_game_invites.h"
#include "citron/lanterna_save_sync.h"

#ifdef ENABLE_WEB_SERVICE
#include "web_service/lanterna_api.h"
#endif

LanternaController::LanternaController(Core::System& system_, QWidget* main_window_,
                                       QObject* parent)
    : QObject(parent), system(system_), main_window(main_window_),
      game_invites(new LanternaGameInvites(system_, this)) {
#ifdef ENABLE_WEB_SERVICE
    Common::LanternaFriends::SetNameResolver(&WebService::LanternaApi::GetNameByPid);
#endif
    friend_poll_timer.setInterval(20000);
    connect(&friend_poll_timer, &QTimer::timeout, this, &LanternaController::PollFriends);
    friend_poll_timer.start();

    PollFriends();
    EnsureChatConnected(); // no-op if not already signed in

    // Covers the "already linked, emulator just relaunched" case -- ProfileManager's own
    // constructor tries this too, but only if it happens to run after this account was
    // linked, which isn't guaranteed to be true this session, and it never syncs the avatar.
    if (Common::LanternaAccount::IsLinked()) {
        ApplyProfileName(Common::LanternaAccount::GetUsername());
        SyncProfileAvatar();
    }
}

LanternaController::~LanternaController() = default;

bool LanternaController::IsLinked() const {
    return Common::LanternaAccount::IsLinked();
}

// Prototype chat server, not the official Lanterna fleet -- this only exists on the
// developer's own test VPS while the feature is being proven out and pitched. No
// LANTERNA_API-style restriction is needed here (unlike the account API, this carries
// no account token, only a bare PID + display name), but an override is still honoured
// so this can point elsewhere without a rebuild.
void LanternaController::EnsureChatConnected() {
    if (!Common::LanternaAccount::IsLinked()) {
        return;
    }
    if (chat_client && chat_client->IsConnected()) {
        return;
    }
    if (!chat_client) {
        chat_client = new LanternaChatClient(this);
        connect(chat_client, &LanternaChatClient::MessageReceived, this,
                [this](const QJsonObject& obj) {
                    const QString type = obj.value(QStringLiteral("type")).toString();
                    if (type == QStringLiteral("invite_received")) {
                        emit ChatInviteReceived(obj.value(QStringLiteral("room_id")).toString(),
                                                obj.value(QStringLiteral("room_name")).toString(),
                                                static_cast<u64>(
                                                    obj.value(QStringLiteral("from_pid")).toDouble()),
                                                obj.value(QStringLiteral("from_name")).toString());
                    } else if (type == QStringLiteral("invite_sent")) {
                        emit ChatInviteSent(static_cast<u64>(
                            obj.value(QStringLiteral("target_pid")).toDouble()));
                    } else if (type == QStringLiteral("member_joined")) {
                        emit ChatMemberJoined(pending_chat_room_id,
                                              static_cast<u64>(obj.value(QStringLiteral("pid")).toDouble()),
                                              obj.value(QStringLiteral("name")).toString());
                    } else if (type == QStringLiteral("room_joined")) {
                        pending_chat_room_id = obj.value(QStringLiteral("room_id")).toString();
                    } else if (type == QStringLiteral("banned")) {
                        emit ChatBanned(obj.value(QStringLiteral("reason")).toString());
                    }
                    emit ChatRawMessage(obj);
                });
        connect(chat_client, &LanternaChatClient::Connected, this, [this] {
            chat_client->SendJson(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("identify")},
                {QStringLiteral("pid"), static_cast<qint64>(Common::LanternaAccount::GetPid())},
                {QStringLiteral("name"),
                 QString::fromStdString(Common::LanternaAccount::GetUsername())},
            });
        });
    }

    QString host = QStringLiteral("144.202.45.50");
    quint16 port = 8600;
    if (const char* env = std::getenv("LANTERNA_CHAT_HOST"); env && *env) {
        host = QString::fromUtf8(env);
    }
    if (const char* env = std::getenv("LANTERNA_CHAT_PORT"); env && *env) {
        port = static_cast<quint16>(std::atoi(env));
    }
    chat_client->Connect(host, port);
}

QString LanternaController::ResolveGameName(const std::string& app_id_hex,
                                            const std::string& hint_name) const {
    if (app_id_hex.empty()) {
        return {};
    }

    u64 program_id = 0;
    try {
        program_id = std::stoull(app_id_hex, nullptr, 16);
    } catch (const std::exception&) {
        return {};
    }
    if (program_id == 0) {
        return {};
    }

    const FileSys::PatchManager pm{program_id, system.GetFileSystemController(),
                                   system.GetContentProvider()};
    const auto [nacp, icon] = pm.GetControlMetadata();
    if (nacp) {
        const auto name = nacp->GetApplicationName();
        if (!name.empty()) {
            return QString::fromStdString(name);
        }
    }
    if (!hint_name.empty()) {
        return QString::fromStdString(hint_name);
    }
    return tr("a game");
}

QString LanternaController::ResolveGameIcon(const std::string& app_id_hex) const {
    if (app_id_hex.empty()) {
        return {};
    }

    u64 program_id = 0;
    try {
        program_id = std::stoull(app_id_hex, nullptr, 16);
    } catch (const std::exception&) {
        return {};
    }
    if (program_id == 0) {
        return {};
    }

    const FileSys::PatchManager pm{program_id, system.GetFileSystemController(),
                                   system.GetContentProvider()};
    const auto [nacp, icon_file] = pm.GetControlMetadata();
    if (!icon_file) {
        return {};
    }
    const std::vector<u8> icon_bytes = icon_file->ReadAllBytes();
    if (icon_bytes.empty()) {
        return {};
    }
    return QString::fromLatin1(QByteArray::fromRawData(
        reinterpret_cast<const char*>(icon_bytes.data()), static_cast<int>(icon_bytes.size()))
                                    .toBase64());
}

std::string LanternaController::GetLocalAppId() const {
    if (!system.IsPoweredOn()) {
        return {};
    }
    return fmt::format("{:016X}", system.GetApplicationProcessProgramID());
}

void LanternaController::SignIn() {
#ifdef ENABLE_WEB_SERVICE
    // Lanterna: native e-mail + password sign-in, without a browser.
    if (signin_dialog) {
        signin_dialog->raise();
        signin_dialog->activateWindow();
        return;
    }
    signin_dialog = new LanternaSignInDialog(main_window);
    signin_dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(signin_dialog.data(), &LanternaSignInDialog::SignInRequested, this,
            &LanternaController::SendSignIn);
    signin_dialog->open();
#else
    emit StatusChanged(tr("This build has no web services support."));
#endif
}

void LanternaController::SendSignIn(const QString& email, const QString& password) {
#ifdef ENABLE_WEB_SERVICE
    QPointer<LanternaController> self(this);
    std::thread{[this, self, login = email.toStdString(), pass = password.toStdString()] {
        auto login_result = WebService::LanternaApi::SignInWithPassword(login, pass);

        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            this,
            [this, self, result = std::move(login_result)] {
                if (!self || !signin_dialog) { // closing the window cancels the sign-in
                    return;
                }
                if (!result.ok) {
                    signin_dialog->ShowError(QString::fromStdString(result.error));
                    return;
                }

                Common::LanternaAccount::Save(result.pid, result.username, result.friend_code,
                                              result.token);
                ApplyProfileName(result.username);
                SyncProfileAvatar();
                Common::LanternaFriends::SetLocalStatus(Common::LanternaFriends::PresenceOnline);
                first_poll = true;
                emit AccountLinked();
                signin_dialog->ShowSignedIn(QString::fromStdString(result.username));
                RefreshFriendCache();
                EnsureChatConnected();
            },
            Qt::QueuedConnection);
    }}.detach();
#else
    (void)email;
    (void)password;
#endif
}

void LanternaController::SignOut() {
    Common::LanternaAccount::Clear();
    Common::LanternaFriends::Set({});
    last_known_status.clear();
    offline_streak.clear();
    if (chat_client) {
        chat_client->Disconnect();
    }
    emit AccountUnlinked();
}

void LanternaController::ManualSaveDownload(u64 title_id) {
#ifdef ENABLE_WEB_SERVICE
    // Belt-and-suspenders: the dialog already hides this action while any game is running,
    // but writing into the save directory while the emulated filesystem layer is mounted by
    // a live session is what actually crashes it, so refuse here regardless of caller.
    if (system.IsPoweredOn()) {
        emit StatusChanged(tr("Stop the running game before downloading a cloud save."));
        return;
    }
    if (!Lanterna::CompatibleTitles::Table().count(title_id)) {
        emit StatusChanged(tr("This game doesn't support cloud saves."));
        return;
    }

    emit StatusChanged(tr("Downloading save from the cloud..."));
    QPointer<LanternaController> self(this);
    std::thread{[this, self, title_id] {
        Lanterna::SaveSync::Pull(system, title_id, /*force=*/true);
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            this, [this, self] {
                if (!self) {
                    return;
                }
                emit StatusChanged(tr("Cloud save applied."));
            }, Qt::QueuedConnection);
    }}.detach();
#else
    emit StatusChanged(tr("This build has no web services support."));
#endif
}

void LanternaController::QuickStart(u64 title_id) {
    emit QuickStartRequested(title_id);
}

void LanternaController::ApplyProfileName(const std::string& name) {
    if (name.empty()) {
        return;
    }

    // This used to construct its own throwaway Service::Account::ProfileManager here, which
    // re-parses the save file into a brand new object -- separate from system.GetProfileManager(),
    // the one live instance every running game and the Profile Manager config page actually read
    // from. Writes landed on disk but never reached the in-memory copy anything else sees, so the
    // rename appeared to silently do nothing (this was the unresolved half of the earlier Balloon
    // World self-profile investigation).
    auto& profile_manager = system.GetProfileManager();
    const auto uuid = profile_manager.GetLastOpenedUser();
    if (uuid.IsInvalid()) {
        return;
    }

    Service::Account::ProfileBase profile{};
    if (!profile_manager.GetProfileBase(uuid, profile)) {
        return;
    }

    const std::string trimmed = name.substr(0, profile.username.size() - 1);
    std::fill(profile.username.begin(), profile.username.end(), '\0');
    std::copy(trimmed.begin(), trimmed.end(), profile.username.begin());

    profile_manager.SetProfileBase(uuid, profile);
    profile_manager.WriteUserSaveFile();
    LOG_INFO(Frontend, "[Lanterna] Renamed the active profile to the account nickname");
}

void LanternaController::SyncProfileAvatar() {
#ifdef ENABLE_WEB_SERVICE
    if (!Common::LanternaAccount::IsLinked()) {
        return;
    }
    auto& profile_manager = system.GetProfileManager();
    const auto uuid = profile_manager.GetLastOpenedUser();
    if (uuid.IsInvalid()) {
        return;
    }
    const u64 pid = Common::LanternaAccount::GetPid();
    std::thread{[this, uuid, pid, guard = QPointer<LanternaController>(this)] {
        const std::string b64 = WebService::LanternaApi::GetAvatarByPid(pid);
        if (b64.empty()) {
            return;
        }
        QMetaObject::invokeMethod(
            this,
            [this, guard, uuid, b64] {
                if (!guard) {
                    return;
                }
                WriteProfileAvatar(uuid, b64);
            },
            Qt::QueuedConnection);
    }}.detach();
#endif
}

void LanternaController::WriteProfileAvatar(const Common::UUID& uuid, const std::string& avatar_b64) {
    QImage image;
    if (!image.loadFromData(QByteArray::fromBase64(QByteArray::fromStdString(avatar_b64)))) {
        return;
    }
    if (image.width() != 256 || image.height() != 256) {
        image = image.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    }

    const auto image_path = QString::fromStdString(Common::FS::PathToUTF8String(
        Common::FS::GetCitronPath(Common::FS::CitronPath::NANDDir) /
        fmt::format("system/save/8000000000000010/su/avators/{}.jpg", uuid.FormattedString())));

    QDir{}.mkpath(QFileInfo(image_path).absolutePath());
    if (image.save(image_path, "JPEG")) {
        LOG_INFO(Frontend, "[Lanterna] Synced the active profile's avatar from the account");
    }
}

void LanternaController::RefreshFriendCache() {
    PollFriends();
}

void LanternaController::NotifyFriendRequestSent(const QString& friend_code) {
    emit FriendRequestSent(friend_code);
}

void LanternaController::PollFriends() {
#ifdef ENABLE_WEB_SERVICE
    if (!Common::LanternaAccount::IsLinked()) {
        return;
    }

    QPointer<LanternaController> self(this);
    std::thread{[this, self] {
        auto fetched = WebService::LanternaApi::GetFriends();
        if (!fetched.ok) {
            return;
        }
        if (!self) {
            return;
        }

        QMetaObject::invokeMethod(
            this,
            [this, self, list = std::move(fetched)] {
                if (!self) {
                    return;
                }
                std::vector<Common::LanternaFriends::Entry> cache;
                cache.reserve(list.friends.size());
                for (const auto& entry : list.friends) {
                    const auto decoded_image =
                        QByteArray::fromBase64(QByteArray::fromStdString(entry.image_base64));
                    u64 account_id = 0;
                    if (!entry.account_hex.empty()) {
                        account_id = std::strtoull(entry.account_hex.c_str(), nullptr, 16);
                    }
                    cache.push_back({entry.pid, entry.name, entry.presence_status, entry.app_field,
                                     std::vector<u8>(decoded_image.begin(), decoded_image.end()),
                                     account_id, entry.is_console});
                }
                Common::LanternaFriends::Set(std::move(cache));
                // [Lanterna] The guest's own INotificationService only ever signals once, at
                // construction -- before this first real poll has a chance to land. Without this,
                // a Friends viewer already on-screen never learns that real data showed up.
                Service::Friend::NotifyFriendsListUpdated();

                const bool suppress_toasts = first_poll;
                first_poll = false;

                std::map<u64, s32> current_status;
                for (const auto& entry : list.friends) {
                    const auto it = last_known_status.find(entry.pid);
                    const bool was_online = it != last_known_status.end() && it->second != 0;

                    // A status of 0 on a single poll can be a mid-transition blip on the
                    // server (e.g. switching presence when joining a match together) rather
                    // than a real disconnect. Require it to repeat on the next poll (~20s)
                    // before treating the friend as actually offline, so a one-poll blip can't
                    // fire a false "went offline" or the false "came online" right after it.
                    if (entry.presence_status == 0 && was_online) {
                        if (++offline_streak[entry.pid] < 2) {
                            current_status[entry.pid] = it->second;
                            continue;
                        }
                        if (!suppress_toasts) {
                            emit FriendWentOffline(entry.pid, QString::fromStdString(entry.name),
                                                   QString::fromStdString(entry.image_base64));
                        }
                    } else {
                        offline_streak.erase(entry.pid);
                        const bool was_offline = it == last_known_status.end() || it->second == 0;
                        if (!suppress_toasts && was_offline && entry.presence_status != 0) {
                            emit FriendCameOnline(entry.pid, QString::fromStdString(entry.name),
                                                  ResolveGameName(entry.app_id, entry.app_name),
                                                  QString::fromStdString(entry.image_base64));
                        }
                    }
                    current_status[entry.pid] = entry.presence_status;
                }
                last_known_status = std::move(current_status);

                std::set<u64> current_requests;
                for (const auto& entry : list.requests) {
                    current_requests.insert(entry.pid);
                    if (!suppress_toasts && !last_known_requests.contains(entry.pid)) {
                        emit FriendRequestReceived(entry.pid, QString::fromStdString(entry.name),
                                                   QString::fromStdString(entry.image_base64));
                    }
                }
                last_known_requests = std::move(current_requests);
            },
            Qt::QueuedConnection);
    }}.detach();
#endif
}
