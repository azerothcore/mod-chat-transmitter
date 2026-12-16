// Events read from database tables every ChatTransmitter.Events.PollInterval seconds.
//
// The extension point for any module or tool: a row added to chat_transmitter_event_queue (characters database)
// is sent to the bot as a notification (source + message) and then deleted. Example:
//   INSERT INTO chat_transmitter_event_queue (source, message) VALUES ('events', 'The Darkmoon Faire is here!');
// In C++ a module can call sChatTransmitter->QueueNotification(source, message) or QueueEvent(type, json) directly.

#include "AsyncCallbackProcessor.h"
#include "DatabaseEnv.h"
#include "QueryCallback.h"

#include "ChatTransmitter.h"
#include "ChatTransmitterScripts.h"

namespace ModChatTransmitter
{
    namespace
    {
        QueryCallbackProcessor callbacks;
        uint32 pollTimer = 0;
        bool eventQueueAvailable = false;
        bool eventQueuePollBusy = false;

        bool TableExists(DatabaseWorkerPool<CharacterDatabaseConnection>& db, std::string const& table)
        {
            return db.Query("SHOW TABLES LIKE '{}'", table) != nullptr;
        }

        void PollEventQueue()
        {
            if (!eventQueueAvailable || eventQueuePollBusy)
            {
                return;
            }

            eventQueuePollBusy = true;
            callbacks.AddCallback(CharacterDatabase.AsyncQuery("SELECT `id`, `source`, `message` FROM `chat_transmitter_event_queue` ORDER BY `id` LIMIT 25")
                .WithCallback([](QueryResult result)
            {
                eventQueuePollBusy = false;
                if (!result)
                {
                    return;
                }

                uint32 lastId = 0;
                do
                {
                    Field* f = result->Fetch();
                    lastId = f[0].Get<uint32>();
                    ChatTransmitter::Instance().QueueNotification(f[1].Get<std::string>(), f[2].Get<std::string>());
                } while (result->NextRow());

                CharacterDatabase.Execute("DELETE FROM `chat_transmitter_event_queue` WHERE `id` <= {}", lastId);
            }));
        }
    }

    void StartEventPoller()
    {
        std::lock_guard<std::recursive_mutex> eventsGuard(EventsLock());
        ChatTransmitter::EventSettings const& s = ChatTransmitter::Instance().Settings();
        pollTimer = 0;
        LoadKilledBosses();

        eventQueueAvailable = s.eventQueue && TableExists(CharacterDatabase, "chat_transmitter_event_queue");
    }

    void UpdateEventPoller(uint32 diff)
    {
        std::lock_guard<std::recursive_mutex> eventsGuard(EventsLock());
        callbacks.ProcessReadyCallbacks();

        pollTimer += diff;
        if (pollTimer < ChatTransmitter::Instance().Settings().pollInterval * IN_MILLISECONDS)
        {
            return;
        }
        pollTimer = 0;

        PollEventQueue();
    }
}
