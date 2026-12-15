#pragma once

#include <Arduino.h>

#include <esp_now.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <functional>
#include <map>
#include <vector>

namespace net {

	/**
	 * @brief Reliable, ordered messaging over ESP-NOW with no 250-byte limit.
	 *
	 * ESP-NOW frames are capped at 250 bytes, so messages are split into fragments
	 * and reassembled by the receiver. Delivery is confirmed per fragment using the
	 * ESP-NOW send callback (MAC-level ACK) with retries — TCP-like reliability
	 * without a router. A whole message (up to 65535 bytes) arrives intact or not
	 * at all.
	 *
	 * Peers must share the same Wi-Fi channel (e.g. both joined to the same AP).
	 */
	class EspNow {
		public:
		/**
		 * @brief Handles a complete message: called with the sender's MAC address, the
		 *        message and its length in bytes.
		 */
		using Handler = std::function<void(const uint8_t mac[6], const uint8_t* data, size_t len)>;

		/**
		 * @brief Starts ESP-NOW; a second call does nothing.
		 *
		 * ESP-NOW needs Wi-Fi started: when Wi-Fi is off it starts it in station mode, and
		 * leaves a mode set by the Wifi module alone.
		 */
		void begin();

		/**
		 * @brief Passes the complete messages to the handler, and drives the message at the
		 *        front of the outgoing queue, one fragment at a time (stop-and-wait).
		 *
		 * Called by Network::loop(), so the handler runs in the network task. A fragment
		 * with no ACK within SEND_TIMEOUT_MS fails, and is resent up to MAX_RETRIES times
		 * before its message is dropped.
		 */
		void loop();

		/**
		 * @brief Sets the handler for every complete message, in place of the previous one.
		 * @param handler Called from loop() with each message.
		 */
		void on_message(Handler handler);

		/**
		 * @brief Adds a peer, unless it is one already.
		 * @param mac The peer's MAC address.
		 * @return true when it is a peer.
		 */
		bool add_peer(const uint8_t mac[6]);

		/**
		 * @brief Queues a message for a peer; loop() sends it, after the ones queued before.
		 * @param mac The peer's MAC address. It is added as a peer when needed.
		 * @param data The message. It is copied.
		 * @param len Its length, in bytes: 1-65535.
		 * @return false when len is out of range. Delivery is not reported.
		 */
		bool send(const uint8_t mac[6], const uint8_t* data, size_t len);

		/**
		 * @brief Queues a text message for a peer; loop() sends it, after the ones queued before.
		 * @param mac The peer's MAC address. It is added as a peer when needed.
		 * @param data The text, sent without its terminating NUL: 1-65535 bytes.
		 * @return false when data is empty or too long. Delivery is not reported.
		 */
		bool send(const uint8_t mac[6], const String& data);

		private:
		/**
		 * @brief A message being sent, and how far the sending has got.
		 */
		struct OutTransfer {
			/** @brief The peer's MAC address. */
			uint8_t mac[6];

			/** @brief The message's id, unique among the messages this board sends. */
			uint32_t msg_id;

			/** @brief The message. */
			std::vector<uint8_t> data;

			/** @brief The number of fragments. */
			uint16_t count;

			/** @brief The fragment being sent, from 0. */
			uint16_t index;

			/** @brief How many times that fragment has failed. */
			uint8_t retries;

			/** @brief That fragment is sent and waits for its ACK. */
			bool in_flight;

			/** @brief When that fragment was sent, in ms since boot. */
			unsigned long sent_ms;
		};

		/**
		 * @brief A message being reassembled from its fragments.
		 */
		struct Reasm {
			/** @brief The message, filled in as its fragments arrive. */
			std::vector<uint8_t> data;

			/** @brief Which fragments have arrived, by index. */
			std::vector<bool> got;

			/** @brief How many fragments are still missing. */
			uint16_t remaining;

			/** @brief When its last fragment arrived, in ms since boot. */
			unsigned long last_ms;
		};

		/**
		 * @brief ESP-NOW's send callback: records whether the peer ACKed the fragment.
		 *
		 * Runs in the Wi-Fi task.
		 * @param mac The peer's MAC address; unused.
		 * @param status Whether the peer ACKed the frame.
		 */
		static void on_send(const uint8_t* mac, esp_now_send_status_t status);

		/**
		 * @brief ESP-NOW's receive callback: passes a frame long enough to hold a fragment
		 *        header to handle_fragment().
		 *
		 * Runs in the Wi-Fi task.
		 * @param mac The sender's MAC address.
		 * @param data The frame.
		 * @param len Its length, in bytes.
		 */
		static void on_recv(const uint8_t* mac, const uint8_t* data, int len);

		/**
		 * @brief Stores a fragment, and queues its message for loop() once it is complete.
		 *
		 * Runs in the Wi-Fi task. Malformed and repeated fragments are ignored, a complete
		 * message is dropped when the queue (8 messages) is full, and any message that has
		 * had no fragment for REASM_TIMEOUT_MS is dropped half-received.
		 * @param mac The sender's MAC address.
		 * @param data The frame: the fragment header, then the payload.
		 * @param len Its length, in bytes.
		 */
		void handle_fragment(const uint8_t* mac, const uint8_t* data, int len);

		/**
		 * @brief Sends a message's current fragment, with its header, adding the peer when
		 *        needed. A frame that cannot even be queued fails at once.
		 * @param transfer The message; marked in flight.
		 */
		void send_fragment(OutTransfer& transfer);

		/**
		 * @brief Adds a peer, unencrypted on the station interface and the current Wi-Fi
		 *        channel, unless it is one already.
		 * @param mac The peer's MAC address.
		 */
		void ensure_peer(const uint8_t mac[6]);

		/** @brief The on_message() handler. */
		Handler handler;

		/** @brief The messages waiting to be sent; the front one is being sent. */
		std::vector<OutTransfer> outgoing;

		/** @brief The messages being reassembled, by the sender's MAC address as a number, then by message id. */
		std::map<uint64_t, std::map<uint32_t, Reasm>> incoming;

		/** @brief The id of the next message sent. */
		uint32_t next_msg_id = 1;

		/** @brief The fragment in flight's status, set by on_send(): 0 pending, 1 success, 2 fail. */
		volatile int send_status = 0;

		/** @brief The complete messages, passed from the Wi-Fi task to loop(); created by begin(). */
		QueueHandle_t delivered = nullptr;
	};

}
