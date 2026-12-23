#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDir>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <QLocalSocket>
#include <algorithm>
#include <iostream>
#include <string>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const auto args = app.arguments();
    auto value = [&](QString key) {
        int i = args.indexOf(key);
        return i >= 0 ? args.value(i + 1) : QString();
    };
    auto pipe = value("--pipe"), token = value("--token");
    const auto wanted=value("--pid");
    if ((args.contains("--pipe") != args.contains("--token")) ||
        (args.contains("--pipe") && (pipe.isEmpty() || token.isEmpty())) ||
        (args.contains("--pid") && (wanted.isEmpty() || wanted.toLongLong()<=0))) {
        std::cerr << "Use --pipe NAME --token TOKEN together, or --pid PID, or no arguments.\n";
        return 2;
    }
    if (pipe.isEmpty()) {
        QStringList names;
#ifdef Q_OS_WIN
        WIN32_FIND_DATAW data;
        HANDLE search=FindFirstFileW(L"\\\\.\\pipe\\*",&data);
        if (search!=INVALID_HANDLE_VALUE) {
            do {
                const auto name=QString::fromWCharArray(data.cFileName);
                if (name.startsWith("Worldbench-discovery-")) names<<name;
            } while (FindNextFileW(search,&data));
            FindClose(search);
        }
#else
        names=QDir(QDir::tempPath()).entryList({"Worldbench-discovery-*"},QDir::System);
#endif
        names.sort();
        QJsonArray sessions;
        for (const auto &name:names) {
            if (!wanted.isEmpty() && name!="Worldbench-discovery-"+wanted) continue;
            QLocalSocket discovery;
            discovery.connectToServer(name);
            if (!discovery.waitForConnected(300)) continue;
            QByteArray info;
            while (!info.contains('\n') && info.size()<16384) {
                if (!discovery.bytesAvailable() && !discovery.waitForReadyRead(300)) break;
                info+=discovery.readAll();
            }
            const auto object=QJsonDocument::fromJson(info).object();
            // Do not accidentally attach a release helper to a development
            // binary, or the other way around.
            if (QDir(object["directory"].toString()).absolutePath().compare(
                QCoreApplication::applicationDirPath(),Qt::CaseInsensitive)!=0) continue;
            const auto server=object["configuration"].toObject()["mcpServers"].toObject()["worldbench"].toObject();
            const auto arguments=server["args"].toArray();
            if (arguments.size()!=4 || arguments[0]!="--pipe" || arguments[2]!="--token" ||
                arguments[1].toString().isEmpty() || arguments[3].toString().isEmpty()) continue;
            sessions.append(object);
        }
        if (args.contains("--list")) {
            QJsonArray list;
            for (const auto &s:sessions) {
                const auto o=s.toObject();
                list.append(QJsonObject{{"pid",o["pid"]},{"directory",o["directory"]}});
            }
            // Listing deliberately omits the ephemeral token.
            std::cout<<QJsonDocument(list).toJson(QJsonDocument::Compact).constData()<<'\n';
            return 0;
        }
        if (sessions.size()!=1) {
            std::cerr << (sessions.isEmpty()?"No running Worldbench session in this installation. Open Worldbench or check its MCP setting.\n":
                         "Multiple Worldbench windows. Use --list, then --pid PID.\n");
            return 3;
        }
        const auto arguments=sessions[0].toObject()["configuration"].toObject()["mcpServers"].toObject()["worldbench"].toObject()["args"].toArray();
        pipe=arguments[1].toString();token=arguments[3].toString();
    }
    QLocalSocket socket;
    socket.connectToServer(pipe);
    if (!socket.waitForConnected(5000)) {
        std::cerr << "Worldbench session unavailable. Reconnect without arguments or select a running --pid.\n";
        return 3;
    }
    // stdio transport: one UTF-8 JSON-RPC message per line; stdout contains protocol only.
    std::string line;
    QByteArray pending;
#ifdef Q_OS_WIN
    // A client can keep stdin open indefinitely, even halfway through a request.
    // Read only bytes already present. Pump the local connection while idle.
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    const bool piped = GetFileType(input) == FILE_TYPE_PIPE;
    char buffer[16384];
    DWORD offset = 0, available = 0;
    int idleWait = 2;
    auto readByte = [&](char &c) {
        if (!piped) return bool(std::cin.get(c));
        while (offset == available) {
            DWORD ready = 0;
            if (!PeekNamedPipe(input,nullptr,0,nullptr,&ready,nullptr)) return false;
            if (ready) {
                offset = 0;
                idleWait = 2;
                if (!ReadFile(input,buffer,std::min<DWORD>(ready,sizeof(buffer)),&available,nullptr) || !available)
                    return false;
                break;
            }
            if (socket.state() != QLocalSocket::ConnectedState) return false;
            if (socket.waitForReadyRead(idleWait)) pending += socket.readAll();
            idleWait = std::min<int>(idleWait*2,80);
            if (pending.size() > 16 * 1024 * 1024 || socket.state() != QLocalSocket::ConnectedState) return false;
        }
        c = buffer[offset++];
        return true;
    };
#else
    auto readByte = [](char &c) { return bool(std::cin.get(c)); };
#endif
    while (true) {
        line.clear();
        char c = 0;
        while (readByte(c) && c != '\n') {
            if (line.size() >= 8 * 1024 * 1024) {
                std::cerr << "Message exceeds 8 MiB\n";
                return 4;
            }
            line.push_back(c);
        }
        if (c != '\n') break;
        QJsonParseError error;
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(line), &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject()) {
            std::cout << "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse "
                         "error\"}}\n"
                      << std::flush;
            continue;
        }
        auto request = doc.object();
        QJsonObject envelope{{"token", token}, {"request", request}};
        socket.write(QJsonDocument(envelope).toJson(QJsonDocument::Compact) + '\n');
        while (socket.bytesToWrite() > 0)
            if (!socket.waitForBytesWritten(5000))
                return 5;
        if (!request.contains("id"))
            continue;
        while (!pending.contains('\n')) {
            if (!socket.bytesAvailable() && !socket.waitForReadyRead(60000)) {
                std::cerr << "Editor disconnected or timed out\n";
                return 6;
            }
            pending += socket.readAll();
            if (pending.size() > 16 * 1024 * 1024)
                return 7;
        }
        int end = pending.indexOf('\n');
        std::cout << pending.left(end).constData() << '\n' << std::flush;
        pending.remove(0, end + 1);
    }
    return 0;
}
