// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_service/service_logic.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <thread>

#include "server_service/arguments_parser.h"

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/debug/log.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/nsd_utils.h"

#include "server_shared/encrypted_request_function.h"
#include "server_shared/encrypted_request_identification_tags.h"
#include "server_shared/nsd_client_hashes.h"
#include "server_shared/server_storage.h"
#include "server_shared/tcp_server.h"

namespace ServiceLogic
{
	constexpr const size_t IdentificationTagsWindowPerDay = 256;

	void startService(const AppArguments& arguments)
	{
		Network::initSocketLib();

		std::filesystem::path workingDir = arguments.workingDir.empty() ? "." : arguments.workingDir;
		std::filesystem::create_directories(workingDir);

		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(workingDir);

		if (!configStorage.has_value())
		{
			Debug::Log::printDebug("Could not open server storage");
			return;
		}

		std::optional<std::array<std::byte, 16>> serverIdResult = configStorage->getOrGenerateServerId();
		if (!serverIdResult.has_value())
		{
			Debug::Log::printDebug("Could not load or save serverId");
			return;
		}
		std::array<std::byte, 16> serverId = std::move(*serverIdResult);

		auto openNsdSocketResult = NsdUtils::openNsdServerSocket(Network::AddressType::IpV4);

		if (std::holds_alternative<std::string>(openNsdSocketResult))
		{
			Debug::Log::printDebug(std::get<std::string>(openNsdSocketResult));
			return;
		}

		const Network::RawSocket nsdSocket = std::get<Network::RawSocket>(openNsdSocketResult);
		std::atomic_bool nsdCloseSocketFlag{};

		const auto stopNsdServer = [nsdSocket, &nsdCloseSocketFlag] {
			if (nsdCloseSocketFlag.load(std::memory_order::acquire) == false)
			{
				nsdCloseSocketFlag.store(true, std::memory_order::seq_cst);
				Network::closeSocket(nsdSocket);
			}
		};

		std::promise<uint16_t> portPromise{};
		std::future<uint16_t> portFuture = portPromise.get_future();

		ServerShared::EncryptedRequestIdentificationTags approvedClientHashes(*configStorage, IdentificationTagsWindowPerDay);
		approvedClientHashes.resetFromStorage();
		auto onClientConnectedFn = [&approvedClientHashes] {
			approvedClientHashes.update();
		};

		const std::filesystem::path targetDir = arguments.targetDir.empty() ? "./server_target_directory" : arguments.targetDir;
		std::filesystem::create_directories(targetDir);

		const auto processClientFn = [&targetDir, &configStorage, &approvedClientHashes](Network::RawSocket socket) {
			TcpServer::Encrypted::handleClient(socket, targetDir, *configStorage, approvedClientHashes.tagMap(), approvedClientHashes.tagMapMutex());
		};

		constexpr Network::AddressType serverAddressType = Network::AddressType::IpV4;
		std::variant<Network::RawSocket, std::string> createSocketResult = createSocket(Network::SocketType::Tcp, serverAddressType);
		if (std::holds_alternative<std::string>(createSocketResult))
		{
			Debug::Log::printDebug("Can't create server socket: {}", std::get<std::string>(createSocketResult));
		}

		const Network::RawSocket serverSocket = std::get<Network::RawSocket>(std::move(createSocketResult));
		Network::AutoclosingSocket autoclosingServerSocket = Network::AutoclosingSocket(serverSocket);

		auto serverThread = std::thread([serverSocket, &configStorage, &portPromise, &onClientConnectedFn, &processClientFn] {
			TcpServer::runServer(
				serverSocket,
				*configStorage,
				"0.0.0.0",
				serverAddressType,
				portPromise,
				onClientConnectedFn,
				processClientFn
			);
		});

		if (auto status = portFuture.wait_for(std::chrono::seconds(3)); status != std::future_status::ready)
		{
			Debug::Log::printDebug("Didn't receive the server port in time");
			return;
		}

		const uint16_t serverPort = portFuture.get();

		const auto initClientHashesAndTagsForNsdFn = ServerShared::makeNsdClientHashesInit(*configStorage);
		std::optional<uint32_t> lastReadBindingVersion;
		const auto updateClientHashesForNsdFn = ServerShared::makeNsdClientHashesUpdater(*configStorage, lastReadBindingVersion);

		const auto onNsdTagConsumedFn = [&configStorage](const Cryptography::IdentificationTagMap::TagPayload& tagMap) {
			configStorage->consumeIdentificationKeyIndexesInPeriod(tagMap.clientIndex, ServerConfigStorage::IdentificationTagType::Nsd, tagMap.periodIndex, tagMap.keyIndexInPeriod);
		};

		std::thread nsdThread([nsdSocket, &nsdCloseSocketFlag, serverId, serverPort, &initClientHashesAndTagsForNsdFn, &updateClientHashesForNsdFn, &onNsdTagConsumedFn] {
			std::array<std::byte, 18> extraData;
			extraData[0] = static_cast<std::byte>(1); // protocol id
			extraData[1] = static_cast<std::byte>(0); // the rest is the server ID
			static_assert(extraData.size() >= 2 + serverId.size());
			std::copy(serverId.begin(), serverId.end(), extraData.begin() + 2);

			HiddenNsdServer::ListenResult result = HiddenNsdServer::listen(
				nsdSocket,
				Network::AddressType::IpV4,
				"0.0.0.0",
				5354,
				serverPort,
				extraData,
				initClientHashesAndTagsForNsdFn,
				updateClientHashesForNsdFn,
				onNsdTagConsumedFn
			);

			if (std::holds_alternative<HiddenNsdServer::SetupError>(result))
			{
				Debug::Log::printDebug("NSD server setup error: '{}'", std::get<HiddenNsdServer::SetupError>(result).error);
			}
			else
			{
				// if we didn't stop intentionally
				if (nsdCloseSocketFlag.load(std::memory_order::acquire) == false)
				{
					Debug::Log::printDebug("NSD server error: '{}'", std::get<HiddenNsdServer::SocketError>(result).error);
					nsdCloseSocketFlag.store(true, std::memory_order::release);
					Network::closeSocket(nsdSocket);
				}
				else
				{
					Debug::Log::printDebug("NSD server stopped without errors");
				}
			}
		});

		serverThread.join();

		stopNsdServer();
		nsdThread.join();

		Network::shutdownSocketLib();
	}
} // namespace ServiceLogic
