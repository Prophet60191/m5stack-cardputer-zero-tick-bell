#include "clock_core.h"
#include "clock_transport.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
namespace {
volatile sig_atomic_t stop=0;
void quit(int) {stop=1;}
using Time=std::chrono::steady_clock;
const std::array<std::string,5> tones{"BELL","CHIME","PULSE","MARIMBA","DIGITAL"};
bool tone(const std::string& name){return std::find(tones.begin(),tones.end(),name)!=tones.end();}
std::string state(){
    if(const char* p=getenv("XDG_STATE_HOME")) if(*p=='/') return std::string(p)+"/tick-bell/state";
    if(const char* p=getenv("HOME")) if(*p=='/') return std::string(p)+"/.local/state/tick-bell/state";
    return "";
}
void wait_child(pid_t p) {if(p>0) while(waitpid(p,nullptr,0)<0&&errno==EINTR){}}
pid_t sound(const std::string& name) {
    if(!tone(name))return -1;
    const char* root=getenv("TICKBELL_SOUND_DIR");
    std::string f=(root&&*root=='/' ? std::string(root) : "/usr/share/tick-bell/tones")+"/"+name+".wav";
    if(access(f.c_str(),R_OK)!=0) return -1;
    pid_t p=fork();
    if(p==0) {
        execl("/usr/bin/paplay","paplay",f.c_str(),static_cast<char*>(nullptr));
        execl("/usr/bin/aplay","aplay","-q",f.c_str(),static_cast<char*>(nullptr));
        _exit(127);
    }
    return p;
}
void pause_media() {
    // Work only with user-session players that advertise the MPRIS interface.
    pid_t child=fork();
    if(child!=0) return;
    FILE* f=popen("/usr/bin/busctl --user --no-pager --no-legend list 2>/dev/null","r");
    if(!f) _exit(1);
    std::vector<std::string> names;
    char line[512];
    while(fgets(line,sizeof line,f)) {
        std::istringstream s(line);std::string n;s>>n;
        if(n.rfind("org.mpris.MediaPlayer2.",0)==0 && n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")==std::string::npos)names.push_back(n);
    }
    pclose(f);
    for(const auto& n:names) {
        pid_t p=fork();
        if(p==0) {execl("/usr/bin/busctl","busctl","--user","--timeout=2","call",n.c_str(),"/org/mpris/MediaPlayer2","org.mpris.MediaPlayer2.Player","Pause",static_cast<char*>(nullptr));_exit(127);}
        wait_child(p);
    }
    _exit(names.empty()?1:0);
}
std::vector<std::string> fields(const std::string& s) {
    std::vector<std::string> out;std::istringstream i(s);std::string f;
    while(std::getline(i,f,'\t')) out.push_back(f);
    return out;
}
void reply(int fd,const std::string& msg) {
    for(size_t i=0;i<msg.size();) {
        const auto n=write(fd,msg.data()+i,msg.size()-i);
        if(n<=0)break;
        i+=static_cast<size_t>(n);
    }
}
}
int main() {
    const auto path=tickbell::socket_path();
    auto storage=state();
    if(storage.empty())return 1;
    umask(0077);
    std::error_code err;
    std::filesystem::create_directories(std::filesystem::path(storage).parent_path(),err);
    if(err){std::cerr<<"Could not create state directory\n";return 1;}
    auto lock=path+".lock";
    auto lockfd=open(lock.c_str(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
    if(lockfd<0||flock(lockfd,LOCK_EX|LOCK_NB)!=0)return 1;
    signal(SIGINT,quit);signal(SIGTERM,quit);signal(SIGPIPE,SIG_IGN);
    sockaddr_un a{};a.sun_family=AF_UNIX;
    if(path.size()>=sizeof a.sun_path)return 1;
    std::memcpy(a.sun_path,path.c_str(),path.size()+1);
    const auto fd=socket(AF_UNIX,SOCK_STREAM,0);if(fd<0)return 1;
    fcntl(fd,F_SETFD,FD_CLOEXEC);
    struct stat st{};
    if(lstat(path.c_str(),&st)==0){if(!S_ISSOCK(st.st_mode)||st.st_uid!=getuid())return 1;if(unlink(path.c_str())!=0)return 1;}
    if(bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof a)!=0||listen(fd,8)!=0){std::perror("Tick & Bell socket");return 1;}
    tickbell::ClockCore core(storage);
    pid_t playing=-1;
    std::string playing_id;
    std::string ring_id,ring_tone;
    auto ring_until=Time::now(), next_play=Time::now();
    while(!stop){
        int status;
        if(playing>0 && waitpid(playing,&status,WNOHANG)!=0){playing=-1;playing_id.clear();}
        while(waitpid(-1,&status,WNOHANG)>0){}
        core.tick();
        for(const auto& e:core.drain_events()) {
            auto f=fields(e);if(f.size()<3)continue;
            if(f[2]=="STOP"){pause_media();continue;}
            if(tone(f[2])){ring_id=f[0]+"\t"+f[1];ring_tone=f[2];ring_until=Time::now()+std::chrono::seconds(60);next_play=Time::now();}
        }
        if(!ring_id.empty()){
            auto snap=core.request("SNAP");
            bool ringing=false;
            std::istringstream lines(snap);std::string l;
            while(std::getline(lines,l)){
                auto f=fields(l);
                if(f.size()>4 && f[0]+"\t"+f[1]==ring_id && ((f[0]=="T"&&f[4]=="RING")||(f[0]=="A"&&f.size()>8&&f[8]=="RING")))ringing=true;
            }
            if(!ringing || Time::now()>=ring_until){
                if(playing>0&&playing_id==ring_id){kill(playing,SIGTERM);}
                ring_id.clear();
            }else if(playing<0 && Time::now()>=next_play){
                playing=sound(ring_tone);playing_id=ring_id;next_play=Time::now()+std::chrono::seconds(3);
            }
        }
        pollfd probe{fd,POLLIN,0};
        if(poll(&probe,1,125)<=0)continue;
        int client=accept(fd,nullptr,nullptr);
        if(client<0)continue;
        fcntl(client,F_SETFD,FD_CLOEXEC);
        timeval timeout{0,110000};
        setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
        setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
        char c;std::string req;
        while(req.size()<=480&&read(client,&c,1)==1&&c!='\n')req.push_back(c);
        if(req.size()>480)reply(client,"ERR\tRequest too long\n");
        else if(req.rfind("PREVIEW\t",0)==0) {
            auto t=req.substr(8);
            if(!tone(t))reply(client,"ERR\tInvalid sound\n");
            else if(!ring_id.empty())reply(client,"ERR\tDismiss the alert first\n");
            else if(playing>0)reply(client,"ERR\tPreview already playing\n");
            else {playing=sound(t);reply(client,playing>0?"OK\n":"ERR\tSound unavailable\n");}
        } else reply(client,core.request(req));
        close(client);
    }
    if(playing>0)kill(playing,SIGTERM);
    close(fd);unlink(path.c_str());
}
