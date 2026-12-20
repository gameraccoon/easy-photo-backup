package com.unnamed.easyphotobackup

object FileSendHelpers {
    private external fun sendFilesNative(
        storageHandle: Long,
        sentFilesHandle: Long,
        serverInfoHandle: Long,
        folders: Array<String>,
        commonRoot: String
    ): String?

    private external fun getSyncStatusNative(
        configStorageHandle: Long,
        sentFilesStorageHandle: Long,
        folders: Array<String>,
        commonRoot: String
    ): LongArray

    private external fun getLastSuccessfulSyncTimestampMsNative(
        sentFilesHandle: Long
    ): Long

    fun sendFiles(
        storage: ClientConfigStorage,
        sentFiles: ClientSentFilesStorage,
        server: ServerConnectionInfo,
        folders: Array<String>,
        commonRoot: String
    ): String? {
        return sendFilesNative(
            storage.getNativeHandle(),
            sentFiles.getNativeHandle(),
            server.getNativeHandle(),
            folders,
            commonRoot
        )
    }

    /**
     * Returns [notBackedUpToAllServers, notBackedUpToAnyServer].
     */
    fun getSyncStatus(
        configStorage: ClientConfigStorage,
        sentFilesStorage: ClientSentFilesStorage,
        folders: Array<String>,
        commonRoot: String
    ): LongArray {
        return getSyncStatusNative(
            configStorage.getNativeHandle(),
            sentFilesStorage.getNativeHandle(),
            folders,
            commonRoot
        )
    }

    fun getLastSuccessfulSyncTimestampMs(
        sentFiles: ClientSentFilesStorage
    ): Long {
        return getLastSuccessfulSyncTimestampMsNative(sentFiles.getNativeHandle())
    }

    init {
        System.loadLibrary("EasyPhotoBackupFfi")
    }
}
