package com.unnamed.easyphotobackup

object FileSendHelpers {
    private external fun sendFilesNative(
        storageHandle: Long,
        sentFilesHandle: Long,
        serverInfoHandle: Long,
        folders: Array<String>,
        commonRoot: String
    ): String?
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

    init {
        System.loadLibrary("EasyPhotoBackupFfi")
    }
}
