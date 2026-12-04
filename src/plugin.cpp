#include "source2mod/ISource2ModPlugin.h"
#include "source2mod/ISource2ModApi.h"
#include "source2mod/ISource2ModNetworkMessages.h"

#include "netmessages.pb.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>

SOURCE2MOD_GLOBALVARS();

namespace
{
    constexpr int kMaxPlayerSlots = 64;
    constexpr auto kLogWindow = std::chrono::seconds(10);

    struct VoiceWindow
    {
        std::chrono::steady_clock::time_point started{};
        std::uint64_t messages = 0;
        std::uint64_t bytesTotal = 0;
        std::uint32_t bytesMax = 0;
        std::int32_t sequenceMax = 0;
        std::uint32_t numPacketsMax = 0;
        int offsetsMax = 0;
        std::uint64_t messagesWithoutAudio = 0;

        void Reset(std::chrono::steady_clock::time_point now)
        {
            started = now;
            messages = 0;
            bytesTotal = 0;
            bytesMax = 0;
            sequenceMax = 0;
            numPacketsMax = 0;
            offsetsMax = 0;
            messagesWithoutAudio = 0;
        }
    };
}

class RezTopAntiCrash final : public ISource2ModPlugin
{
public:
    bool Load(ISource2ModAPI* api, char* error, size_t maxlen, bool late) override
    {
        SOURCE2MOD_SAVEVARS();

        m_incomingHookId = g_pSource2ModNetworkMessages->HookClientMessage(
            { this, &RezTopAntiCrash::OnClientMessage }
        );

        if (m_incomingHookId == 0)
        {
            if (error && maxlen > 0)
                std::snprintf(error, maxlen, "Could not register incoming client-message hook");
            return false;
        }

        m_outgoingHookId = g_pSource2ModNetworkMessages->HookServerMessage(
            { this, &RezTopAntiCrash::OnServerMessage }
        );

        if (m_outgoingHookId == 0)
        {
            g_pSource2ModNetworkMessages->UnhookClientMessage(m_incomingHookId);
            m_incomingHookId = 0;

            if (error && maxlen > 0)
                std::snprintf(error, maxlen, "Could not register outgoing server-message hook");
            return false;
        }

        SOURCE2MOD_LOG(
            "[RezTopAntiCrash] Loaded. Incoming clc_VoiceData and outgoing "
            "svc_VoiceData are monitor-only; no messages are blocked.\n"
        );
        return true;
    }

    bool Unload(char* error, size_t maxlen) override
    {
        if (g_pSource2ModNetworkMessages)
        {
            if (m_outgoingHookId != 0)
            {
                g_pSource2ModNetworkMessages->UnhookServerMessage(m_outgoingHookId);
                m_outgoingHookId = 0;
            }

            if (m_incomingHookId != 0)
            {
                g_pSource2ModNetworkMessages->UnhookClientMessage(m_incomingHookId);
                m_incomingHookId = 0;
            }
        }

        SOURCE2MOD_LOG("[RezTopAntiCrash] Unloaded.\n");
        return true;
    }

    const char* GetName() override { return "RezTopAntiCrash"; }
    const char* GetVersion() override { return "0.2.0"; }
    const char* GetAuthor() override { return "RezTop"; }
    const char* GetDescription() override
    {
        return "Monitor incoming and outgoing CS2 voice messages for anomalous traffic";
    }

private:
    static void CollectAudioStats(VoiceWindow& window, void* msg)
    {
        if (!g_pSource2ModNetworkMessages->HasField(msg, "audio"))
        {
            ++window.messagesWithoutAudio;
            return;
        }

        void* audio = g_pSource2ModNetworkMessages->GetNestedMessage(msg, "audio");
        if (audio == nullptr)
        {
            ++window.messagesWithoutAudio;
            return;
        }

        // Query the protobuf bytes length without copying untrusted payload data.
        const int voiceBytes =
            g_pSource2ModNetworkMessages->GetBytes(nullptr, audio, "voice_data");

        const int sequenceBytes =
            g_pSource2ModNetworkMessages->GetInt32(audio, "sequence_bytes");

        const std::uint32_t numPackets =
            g_pSource2ModNetworkMessages->GetUInt32(audio, "num_packets");

        const int offsetsCount =
            g_pSource2ModNetworkMessages->GetRepeatedFieldSize(audio, "packet_offsets");

        if (voiceBytes > 0)
        {
            window.bytesTotal += static_cast<std::uint64_t>(voiceBytes);
            if (static_cast<std::uint32_t>(voiceBytes) > window.bytesMax)
                window.bytesMax = static_cast<std::uint32_t>(voiceBytes);
        }

        if (sequenceBytes > window.sequenceMax)
            window.sequenceMax = sequenceBytes;

        if (numPackets > window.numPacketsMax)
            window.numPacketsMax = numPackets;

        if (offsetsCount > window.offsetsMax)
            window.offsetsMax = offsetsCount;
    }

    static void LogWindow(const char* direction, int playerSlot, VoiceWindow& window)
    {
        SOURCE2MOD_LOG(
            "[RezTopAntiCrash] VoiceGuard direction=%s slot=%d window=10s "
            "messages=%llu bytes_total=%llu bytes_max=%u sequence_max=%d "
            "num_packets_max=%u offsets_max=%d missing_audio=%llu\n",
            direction,
            playerSlot,
            static_cast<unsigned long long>(window.messages),
            static_cast<unsigned long long>(window.bytesTotal),
            window.bytesMax,
            window.sequenceMax,
            window.numPacketsMax,
            window.offsetsMax,
            static_cast<unsigned long long>(window.messagesWithoutAudio)
        );
    }

    Action OnClientMessage(CPlayerSlot slot, int messageid, void* msg)
    {
        if (messageid != clc_VoiceData || msg == nullptr)
            return Action::Ignore;

        const int playerSlot = slot.Get();
        if (playerSlot < 0 || playerSlot >= kMaxPlayerSlots)
            return Action::Ignore;

        const auto now = std::chrono::steady_clock::now();

        std::lock_guard<std::mutex> lock(m_mutex);
        VoiceWindow& window = m_incomingWindows[static_cast<std::size_t>(playerSlot)];

        if (window.started == std::chrono::steady_clock::time_point{})
            window.Reset(now);

        ++window.messages;
        CollectAudioStats(window, msg);

        if (now - window.started >= kLogWindow)
        {
            LogWindow("in", playerSlot, window);
            window.Reset(now);
        }

        // Monitor-only: never suppress normal incoming voice traffic.
        return Action::Ignore;
    }

    Action OnServerMessage(std::uint64_t* clients, int messageid, void* msg)
    {
        if (messageid != svc_VoiceData || clients == nullptr || msg == nullptr)
            return Action::Ignore;

        const std::uint64_t recipients = *clients;
        if (recipients == 0)
            return Action::Ignore;

        const auto now = std::chrono::steady_clock::now();

        std::lock_guard<std::mutex> lock(m_mutex);

        // Source2Mod documents this mask as one recipient bit per player slot.
        for (int playerSlot = 0; playerSlot < kMaxPlayerSlots; ++playerSlot)
        {
            const std::uint64_t bit = (std::uint64_t{1} << playerSlot);
            if ((recipients & bit) == 0)
                continue;

            VoiceWindow& window = m_outgoingWindows[static_cast<std::size_t>(playerSlot)];

            if (window.started == std::chrono::steady_clock::time_point{})
                window.Reset(now);

            ++window.messages;
            CollectAudioStats(window, msg);

            if (now - window.started >= kLogWindow)
            {
                LogWindow("out", playerSlot, window);
                window.Reset(now);
            }
        }

        // Monitor-only: let the original server message continue unchanged.
        return Action::Ignore;
    }

    Source2ModNetMessageHookId m_incomingHookId = 0;
    Source2ModNetMessageHookId m_outgoingHookId = 0;
    std::array<VoiceWindow, kMaxPlayerSlots> m_incomingWindows{};
    std::array<VoiceWindow, kMaxPlayerSlots> m_outgoingWindows{};
    std::mutex m_mutex;
};

RezTopAntiCrash g_Plugin;
SOURCE2MOD_EXPOSE(g_Plugin);
