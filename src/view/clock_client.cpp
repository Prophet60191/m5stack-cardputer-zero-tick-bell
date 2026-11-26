#include "clock_client.h"
#include "clock_transport.h"
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
namespace tickbell {
std::string request(const std::string& line) {
    if (line.size() > 480 || line.find_first_of("\r\n") != std::string::npos)
        return "ERR\tInvalid request\n";
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return "ERR\tAlarm service unavailable\n";
    const auto fail = [fd](){ close(fd); return std::string("ERR\tAlarm service unavailable\n"); };
    const timeval timeout{0, 130000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
    sockaddr_un a{}; a.sun_family = AF_UNIX;
    auto path = socket_path();
    if (path.size() >= sizeof a.sun_path) return fail();
    std::memcpy(a.sun_path, path.c_str(), path.size()+1);
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) return fail();
    auto msg = line + "\n";
    for (size_t done=0; done<msg.size();) {
#ifdef MSG_NOSIGNAL
        auto n=send(fd, msg.data()+done, msg.size()-done, MSG_NOSIGNAL);
#else
        auto n=send(fd, msg.data()+done, msg.size()-done, 0);
#endif
        if (n<=0) return fail();
        done+=static_cast<size_t>(n);
    }
    shutdown(fd, SHUT_WR);
    std::string answer;
    char data[2048];
    for (;;) {
        const auto n=read(fd, data, sizeof data);
        if (n<0) { if(errno==EINTR) continue; return fail(); }
        if (n==0) break;
        answer.append(data, static_cast<size_t>(n));
        if (answer.size()>32768) return fail();
    }
    close(fd);
    return answer;
}
}
