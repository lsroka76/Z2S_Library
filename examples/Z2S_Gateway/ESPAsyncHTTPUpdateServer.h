#ifndef __ASYNC_HTTP_UPDATE_SERVER_H
#define __ASYNC_HTTP_UPDATE_SERVER_H

#include <ESPAsyncWebServer.h>

enum UpdateType
{
    FIRMWARE,
    FILE_SYSTEM,
    NCP_FIRMWARE,
    ZB_STORAGE
};

enum UpdateResult
{
    UPDATE_OK,
    UPDATE_ABORT,
    UPDATE_ERROR,
};

typedef void (*ESPAsyncHTTPUpdateServer_event)(const UpdateType type, int &result);

class ESPAsyncHTTPUpdateServer
{
public:
    ESPAsyncHTTPUpdateServer_event onUpdateBegin = NULL;
    ESPAsyncHTTPUpdateServer_event onUpdateEnd = NULL;

    ESPAsyncHTTPUpdateServer();

    void setup(AsyncWebServer *server)
    {
        setup(server, emptyString, emptyString);
    }

    void setup(AsyncWebServer *server, const String &path)
    {
        setup(server, path, emptyString, emptyString);
    }

    void setup(AsyncWebServer *server, const String &username, const String &password)
    {
        setup(server, "/update", username, password);
    }

    void setup(AsyncWebServer *server, const String &path, const String &username, const String &password);

    void updateCredentials(const String &username, const String &password)
    {
        _username = username;
        _password = password;
    }

    // onUpdateBegin may refuse an upload with a readable reason
    void setUpdaterError(const char *msg) { _updaterError = msg; }

protected:
    void _setUpdaterError();
    void _abortUpload(const char *reason);
    void _finishStats(bool ok);

private:
    AsyncWebServer *_server;
    String _username;
    String _password;
    bool _authenticated;
    String _updaterError;
    UpdateType _updateType;
    int _updateResult;

    // The upload in progress. A request that stops before its last chunk
    // (closed tab, Wi-Fi drop) must abort the Update session, otherwise
    // every later Update.begin() fails with "No Error" until a restart.
    AsyncWebServerRequest *_uploadRequest = nullptr;
    bool _uploadActive = false;
    uint32_t _uploadStartMs = 0;
    size_t _uploadBytes = 0;
    uint32_t _uploadChunks = 0;
    uint32_t _uploadMaxWriteMs = 0;
    uint32_t _uploadWriteMs = 0;
    uint32_t _uploadMinHeap = 0;
};

#endif
