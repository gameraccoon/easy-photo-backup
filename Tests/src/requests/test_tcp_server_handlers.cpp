// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/noise/noise_kk_handshake.h"
#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/cryptography/utils/random.h"
#include "common_shared/network/protocol.h"
#include "common_shared/network/utils.h"
#include "common_shared/serialization/number_serialization.h"

#include "client_shared/pairing_interactive_request.h"
#include "client_shared/request_answers.h"

#include "server_shared/encrypted_request_function.h"
#include "server_shared/pairing_request_function.h"
#include "server_shared/server_storage.h"
#include "server_shared/tcp_server.h"

namespace
{
	class TestBytePipe
	{
	public:
		void send(std::span<const std::byte> buffer) noexcept
		{
			std::lock_guard lock(mMutex);
			mStream.insert(mStream.end(), buffer.begin(), buffer.end());
		}

		int recv(std::span<std::byte> buffer) noexcept
		{
			const auto timeStart = std::chrono::steady_clock::now();
			while (true)
			{
				if (std::chrono::steady_clock::now() - timeStart >= std::chrono::seconds(1)) [[unlikely]]
				{
					ADD_FAILURE() << "Message pipe timeout";
					return -1;
				}

				std::unique_lock lock(mMutex);
				if (mStream.empty())
				{
					lock.unlock();
					std::this_thread::yield();
					continue;
				}

				const size_t bytesToRead = std::min(buffer.size(), mStream.size());
				std::copy(mStream.begin(), mStream.begin() + bytesToRead, buffer.begin());
				mStream.erase(mStream.begin(), mStream.begin() + bytesToRead);
				return static_cast<int>(bytesToRead);
			}
		}

	private:
		std::mutex mMutex;
		std::vector<std::byte> mStream;
	};
} // namespace

class TcpServerHandlersTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_tcp_server_handlers";
	static constexpr size_t TagsPerPeriod = 256;

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		Network::gSendTestMock = nullptr;
		Network::gRecvTestMock = nullptr;
		Network::gTestDisableRealSockets = false;
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static void mockRecvOnce(std::vector<std::byte> message)
	{
		Network::gRecvTestMock = [message = std::move(message)](Network::RawSocket /*socket*/, char* buffer, int bufferSize, int /*flags*/) mutable -> int {
			const size_t bytesToCopy = std::min<size_t>(message.size(), static_cast<size_t>(bufferSize));
			std::copy(message.begin(), message.begin() + bytesToCopy, reinterpret_cast<std::byte*>(buffer));
			message.erase(message.begin(), message.begin() + bytesToCopy);
			return static_cast<int>(bytesToCopy);
		};
	}

	static std::vector<std::byte> serializeTag(const uint64_t tag)
	{
		std::array<std::byte, sizeof(uint64_t)> buffer{};
		Serialization::writeUint64(std::span<std::byte>(buffer), tag);
		return std::vector<std::byte>(buffer.begin(), buffer.end());
	}

	static std::vector<std::byte> serializeTagWithInvalidHandshake(const uint64_t tag)
	{
		std::vector<std::byte> message = serializeTag(tag);
		message.resize(message.size() + Noise::NoiseKK::Message1ExpectedSize, std::byte{ 0 });
		return message;
	}

	static uint64_t addSingleTag(Cryptography::IdentificationTagMap& tagMap, const Cryptography::HashResult& hash, const uint32_t period)
	{
		const std::array<uint32_t, 1> consumedIndexes{};
		tagMap.appendOneClientTagsForPeriods(hash, 0, static_cast<int32_t>(period), static_cast<int32_t>(period), std::span<const uint32_t>(consumedIndexes));
		return Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(hash, period, 0);
	}

	static ServerConfigStorage::ClientBinding makeBinding()
	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "client";
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		return binding;
	}
};

TEST_F(TcpServerHandlersTest, MessageTooShort_PairingHandleClient_DoesNotSendOrCallCallback)
{
	Network::gTestDisableRealSockets = true;
	mockRecvOnce({ std::byte{ 0 }, std::byte{ 5 } });

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	bool callbackCalled = false;
	TcpServer::Pairing::handleClient(1, [&callbackCalled](Requests::PendingClientBinding&& /*binding*/) {
		callbackCalled = true;
	});

	EXPECT_FALSE(callbackCalled);
	EXPECT_FALSE(sent);
}

TEST_F(TcpServerHandlersTest, FailingRecv_PairingHandleClient_DoesNotSendOrCallCallback)
{
	Network::gTestDisableRealSockets = true;
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*bufferSize*/, int /*flags*/) -> int {
		return -1;
	};

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	bool callbackCalled = false;
	TcpServer::Pairing::handleClient(1, [&callbackCalled](Requests::PendingClientBinding&& /*binding*/) {
		callbackCalled = true;
	});

	EXPECT_FALSE(callbackCalled);
	EXPECT_FALSE(sent);
}

TEST_F(TcpServerHandlersTest, UnsupportedProtocolVersion_PairingHandleClient_SendsSupportedVersions)
{
	Network::gTestDisableRealSockets = true;

	std::array<std::byte, 3> message{};
	Serialization::writeUint16(message[0], message[1], Protocol::NetworkProtocolVersion - 1);
	message[2] = static_cast<std::byte>(Protocol::RequestId::Pair);
	mockRecvOnce(std::vector<std::byte>(message.begin(), message.end()));

	std::vector<std::byte> sent;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* buffer, int dataSize, int /*flags*/) -> int {
		sent.insert(sent.end(), reinterpret_cast<const std::byte*>(buffer), reinterpret_cast<const std::byte*>(buffer) + dataSize);
		return dataSize;
	};

	bool callbackCalled = false;
	AssertHelper::ScopedAssertDisabler assertDisabler{};
	TcpServer::Pairing::handleClient(1, [&callbackCalled](Requests::PendingClientBinding&& /*binding*/) {
		callbackCalled = true;
	});

	EXPECT_FALSE(callbackCalled);

	const std::array<std::byte, 5> expectedAnswer{
		static_cast<std::byte>(Protocol::RequestAnswerId::UnsupportedProtocolVersion),
		std::byte{ 0 },
		std::byte{ Protocol::NetworkProtocolVersion },
		std::byte{ 0 },
		std::byte{ Protocol::NetworkProtocolVersion },
	};
	assertSpansEqual(sent, std::span<const std::byte>(expectedAnswer));
}

TEST_F(TcpServerHandlersTest, UnknownRequestId_PairingHandleClient_DoesNotSendOrCallCallback)
{
	Network::gTestDisableRealSockets = true;

	std::array<std::byte, 3> message{};
	Serialization::writeUint16(message[0], message[1], Protocol::NetworkProtocolVersion);
	message[2] = std::byte{ 200 };
	mockRecvOnce(std::vector<std::byte>(message.begin(), message.end()));

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	bool callbackCalled = false;
	AssertHelper::ScopedAssertDisabler assertDisabler{};
	TcpServer::Pairing::handleClient(1, [&callbackCalled](Requests::PendingClientBinding&& /*binding*/) {
		callbackCalled = true;
	});

	EXPECT_FALSE(callbackCalled);
	EXPECT_FALSE(sent);
}

TEST_F(TcpServerHandlersTest, ValidPairRequest_PairingHandleClient_InvokesCallbackWithHandshakeResults)
{
	Network::gTestDisableRealSockets = true;

	TestBytePipe clientToServerMessages;
	TestBytePipe serverToClientMessages;

	constexpr Network::RawSocket clientSocket = 10;
	constexpr Network::RawSocket serverSocket = 11;

	Network::gSendTestMock = [&clientToServerMessages, &serverToClientMessages](Network::RawSocket socket, const char* buffer, int dataSize, int /*flags*/) -> int {
		if (socket == clientSocket)
		{
			clientToServerMessages.send(std::span<const std::byte>(reinterpret_cast<const std::byte*>(buffer), dataSize));
		}
		else if (socket == serverSocket)
		{
			serverToClientMessages.send(std::span<const std::byte>(reinterpret_cast<const std::byte*>(buffer), dataSize));
		}
		else
		{
			EXPECT_FALSE(true) << "Unexpected send caller";
		}
		return dataSize;
	};

	Network::gRecvTestMock = [&clientToServerMessages, &serverToClientMessages](Network::RawSocket socket, char* buffer, int bufferSize, int /*flags*/) -> int {
		if (socket == clientSocket)
		{
			return serverToClientMessages.recv(std::span<std::byte>(reinterpret_cast<std::byte*>(buffer), bufferSize));
		}
		if (socket == serverSocket)
		{
			return clientToServerMessages.recv(std::span<std::byte>(reinterpret_cast<std::byte*>(buffer), bufferSize));
		}
		EXPECT_FALSE(true) << "Unexpected recv caller";
		return -1;
	};

	std::optional<RequestAnswers::RequestAnswer> clientAnswer;
	std::thread clientThread([&clientAnswer] {
		clientAnswer = Requests::sendAndProcessPairingInteractiveRequest(clientSocket);
	});

	std::optional<Requests::PendingClientBinding> receivedBinding;
	TcpServer::Pairing::handleClient(serverSocket, [&receivedBinding](Requests::PendingClientBinding&& binding) {
		receivedBinding.emplace(std::move(binding));
	});

	clientThread.join();

	ASSERT_TRUE(clientAnswer.has_value());
	ASSERT_TRUE(std::holds_alternative<Protocol::RequestAnswers::Pair>(*clientAnswer));
	const Protocol::RequestAnswers::Pair& pairAnswer = std::get<Protocol::RequestAnswers::Pair>(*clientAnswer);

	ASSERT_TRUE(receivedBinding.has_value());
	EXPECT_EQ(receivedBinding->remoteStaticKey, pairAnswer.staticKeys.publicKey());
	EXPECT_EQ(receivedBinding->chainingKey, pairAnswer.chainingKey);
}

TEST_F(TcpServerHandlersTest, MessageTooShort_EncryptedHandleClient_DoesNotConsumeTagOrSend)
{
	Network::gTestDisableRealSockets = true;

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	Cryptography::IdentificationTagMap tags(TagsPerPeriod);
	Cryptography::HashResult hash;
	Cryptography::fillWithRandomBytes(hash);
	const uint64_t tag = addSingleTag(tags, hash, 5);

	mockRecvOnce({ std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 } });

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	std::mutex tagsMutex;
	TcpServer::Encrypted::handleClient(1, TEST_DATA_PATH, *storage, tags, tagsMutex);

	EXPECT_FALSE(sent);
	EXPECT_TRUE(tags.consumeTag(tag).has_value());
}

TEST_F(TcpServerHandlersTest, RecvFails_EncryptedHandleClient_DoesNotConsumeTagOrSend)
{
	Network::gTestDisableRealSockets = true;

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	Cryptography::IdentificationTagMap tags(TagsPerPeriod);
	Cryptography::HashResult hash;
	Cryptography::fillWithRandomBytes(hash);
	const uint64_t tag = addSingleTag(tags, hash, 5);

	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*bufferSize*/, int /*flags*/) -> int {
		return -1;
	};

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	std::mutex tagsMutex;
	TcpServer::Encrypted::handleClient(1, TEST_DATA_PATH, *storage, tags, tagsMutex);

	EXPECT_FALSE(sent);
	EXPECT_TRUE(tags.consumeTag(tag).has_value());
}

TEST_F(TcpServerHandlersTest, UnknownTag_EncryptedHandleClient_DoesNotConsumeKnownTagOrSend)
{
	Network::gTestDisableRealSockets = true;

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	Cryptography::IdentificationTagMap tags(TagsPerPeriod);
	Cryptography::HashResult knownHash;
	Cryptography::fillWithRandomBytes(knownHash);
	const uint64_t knownTag = addSingleTag(tags, knownHash, 5);

	Cryptography::HashResult unknownHash;
	Cryptography::fillWithRandomBytes(unknownHash);
	mockRecvOnce(serializeTagWithInvalidHandshake(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(unknownHash, 5, 0)));

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	std::mutex tagsMutex;
	TcpServer::Encrypted::handleClient(1, TEST_DATA_PATH, *storage, tags, tagsMutex);

	EXPECT_FALSE(sent);
	EXPECT_TRUE(tags.consumeTag(knownTag).has_value());
}

TEST_F(TcpServerHandlersTest, KnownTagWithoutClientBinding_EncryptedHandleClient_ConsumesTagWithoutSending)
{
	Network::gTestDisableRealSockets = true;

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	Cryptography::IdentificationTagMap tags(TagsPerPeriod);
	Cryptography::HashResult hash;
	Cryptography::fillWithRandomBytes(hash);
	const uint64_t tag = addSingleTag(tags, hash, 5);

	mockRecvOnce(serializeTagWithInvalidHandshake(tag));

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	std::mutex tagsMutex;
	TcpServer::Encrypted::handleClient(1, TEST_DATA_PATH, *storage, tags, tagsMutex);

	EXPECT_FALSE(sent);
	EXPECT_FALSE(tags.consumeTag(tag).has_value());
}

TEST_F(TcpServerHandlersTest, NoProcessClientFn_RunServer_ReturnsErrorWithoutTouchingSocket)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	std::promise<uint16_t> portPromise;
	std::future<uint16_t> portFuture = portPromise.get_future();
	bool onClientConnectedCalled = false;

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const std::optional<std::string> result = TcpServer::runServer(
		static_cast<Network::RawSocket>(0),
		*storage,
		"127.0.0.1",
		Network::AddressType::IpV4,
		portPromise,
		[&onClientConnectedCalled] {
			onClientConnectedCalled = true;
		},
		{}
	);

	ASSERT_TRUE(result.has_value());
	EXPECT_NE(result->find("processClientFn"), std::string::npos);
	EXPECT_FALSE(onClientConnectedCalled);
	EXPECT_EQ(portFuture.wait_for(std::chrono::seconds(0)), std::future_status::timeout);
}

TEST_F(TcpServerHandlersTest, KnownTagWithClientBinding_EncryptedHandleClient_ConsumesTagAndStopsOnBadHandshake)
{
	Network::gTestDisableRealSockets = true;

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());
	ASSERT_TRUE(storage->addConfirmedClientBinding(makeBinding()).has_value());

	Cryptography::IdentificationTagMap tags(TagsPerPeriod);
	Cryptography::HashResult hash;
	Cryptography::fillWithRandomBytes(hash);
	const uint64_t tag = addSingleTag(tags, hash, 5);

	mockRecvOnce(serializeTagWithInvalidHandshake(tag));

	bool sent = false;
	Network::gSendTestMock = [&sent](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		sent = true;
		return dataSize;
	};

	std::mutex tagsMutex;
	AssertHelper::ScopedAssertDisabler assertDisabler{};
	TcpServer::Encrypted::handleClient(1, TEST_DATA_PATH, *storage, tags, tagsMutex);

	EXPECT_FALSE(sent);
	EXPECT_FALSE(tags.consumeTag(tag).has_value());
}
