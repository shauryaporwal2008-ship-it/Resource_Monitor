#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <ncurses.h>
#include <sstream>
#include <string>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

using namespace std;

static volatile sig_atomic_t running = 1;
void stopProgram(int) { running = 0; }

struct Process {
    int pid = 0;
    string name, state;
    double cpu = 0.0, memMB = 0.0;
};

struct Snapshot {
    double cpu = 0.0, memUsed = 0.0, memTotal = 0.0;
    double diskUsed = 0.0, diskTotal = 0.0;
};

class ResourceMonitor {
    map<int, unsigned long long> previousProcTicks;
    unsigned long long previousTotalTicks = 0;
    unsigned long long lastTotalDelta = 0;
    vector<Snapshot> history;
    const size_t historyCapacity = 60;
    bool logging = false;
    ofstream logFile;

    unsigned long long readTotalCpuTicks() {
        ifstream in("/proc/stat");
        string label;
        unsigned long long user=0,nice=0,system=0,idle=0,iowait=0,irq=0,softirq=0,steal=0;
        in >> label >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal;
        return user+nice+system+idle+iowait+irq+softirq+steal;
    }

    double readCpuUsage() {
        ifstream in("/proc/stat");
        string label;
        unsigned long long user=0,nice=0,system=0,idle=0,iowait=0,irq=0,softirq=0,steal=0;
        in >> label >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal;
        unsigned long long idleAll=idle+iowait;
        unsigned long long total=user+nice+system+idle+iowait+irq+softirq+steal;
        static unsigned long long previousIdle=0;
        if (previousTotalTicks == 0) {
            previousTotalTicks=total;
            previousIdle=idleAll;
            lastTotalDelta=0;
            return 0.0;
        }
        unsigned long long totalDiff=total-previousTotalTicks;
        lastTotalDelta=totalDiff;
        unsigned long long idleDiff=idleAll-previousIdle;
        previousIdle=idleAll;
        previousTotalTicks=total;
        if (!totalDiff) return 0.0;
        return 100.0 * (1.0 - static_cast<double>(idleDiff)/totalDiff);
    }

    void readMemory(double &used, double &total) {
        ifstream in("/proc/meminfo");
        string key, unit;
        unsigned long long value, memTotal=0, available=0;
        while (in >> key >> value >> unit) {
            if (key=="MemTotal:") memTotal=value;
            else if (key=="MemAvailable:") available=value;
        }
        total=memTotal/1024.0;
        used=(memTotal-available)/1024.0;
    }

    void readDisk(double &used, double &total) {
        struct statvfs info {};
        if (statvfs("/", &info) != 0) { used=total=0; return; }
        total=static_cast<double>(info.f_blocks)*info.f_frsize/(1024.0*1024.0*1024.0);
        double available=static_cast<double>(info.f_bavail)*info.f_frsize/(1024.0*1024.0*1024.0);
        used=total-available;
    }

    vector<Process> readProcesses() {
        vector<Process> result;
        DIR *dir=opendir("/proc");
        if (!dir) return result;
        struct dirent *entry;
        unsigned long long totalTicks=readTotalCpuTicks();
        long ticksPerSecond=sysconf(_SC_CLK_TCK);
        map<int,unsigned long long> currentTicks;

        while ((entry=readdir(dir)) != nullptr) {
            if (!isdigit(entry->d_name[0])) continue;
            int pid=atoi(entry->d_name);
            string path="/proc/"+string(entry->d_name)+"/stat";
            ifstream stat(path);
            string line;
            if (!getline(stat,line)) continue;
            size_t left=line.find('('), right=line.rfind(')');
            if (left==string::npos || right==string::npos || right<=left) continue;
            Process p; p.pid=pid; p.name=line.substr(left+1,right-left-1);
            istringstream fields(line.substr(right+2));
            vector<string> f; string token;
            while (fields>>token) f.push_back(token);
            if (f.size()<22) continue;
            p.state=f[0];
            unsigned long long utime=0,stime=0;
            try { utime=stoull(f[11]); stime=stoull(f[12]); } catch (...) { continue; }
            unsigned long long procTicks=utime+stime;
            currentTicks[pid]=procTicks;
            auto old=previousProcTicks.find(pid);
            if (old!=previousProcTicks.end() && totalTicks>previousTotalTicks && ticksPerSecond>0) {
                // Percentage of total machine CPU time since the previous sample.
                double totalDelta=static_cast<double>(totalTicks-previousTotalTicks);
                p.cpu=100.0*static_cast<double>(procTicks-old->second)/totalDelta;
            }
            string statusPath="/proc/"+to_string(pid)+"/status";
            ifstream status(statusPath);
            string key; unsigned long long kb;
            while (status>>key) {
                if (key=="VmRSS:") { status>>kb; p.memMB=kb/1024.0; break; }
                string rest; getline(status,rest);
            }
            result.push_back(p);
        }
        closedir(dir);
        previousProcTicks.swap(currentTicks);
        return result;
    }

    string level(double value) {
        if (value < 30) return "LOW";
        if (value < 70) return "NORMAL";
        if (value < 90) return "HIGH";
        return "CRITICAL";
    }

    void drawBar(int y, int x, int width, double value) {
        int filled=static_cast<int>(width*max(0.0,min(100.0,value))/100.0);
        mvhline(y,x,' ',width);
        if (filled>0) mvhline(y,x,ACS_CKBOARD,filled);
    }

public:
    void run() {
        signal(SIGINT,stopProgram);
        signal(SIGTERM,stopProgram);
        initscr(); cbreak(); noecho(); curs_set(0); keypad(stdscr,TRUE); nodelay(stdscr,TRUE);
        int refreshSeconds=2;
        bool sortByMemory=false;
        while (running) {
            Snapshot s;
            s.cpu=readCpuUsage();
            readMemory(s.memUsed,s.memTotal);
            readDisk(s.diskUsed,s.diskTotal);
            vector<Process> processes=readProcesses();
            sort(processes.begin(),processes.end(),[&](const Process&a,const Process&b){
                return sortByMemory ? a.memMB>b.memMB : a.cpu>b.cpu;
            });
            history.push_back(s);
            if (history.size()>historyCapacity) history.erase(history.begin());
            if (logging) {
                if (!logFile.is_open()) logFile.open("resource_log.csv",ios::app);
                if (logFile) logFile<<time(nullptr)<<','<<fixed<<setprecision(2)<<s.cpu<<','<<s.memUsed<<','<<s.memTotal<<','<<s.diskUsed<<','<<s.diskTotal<<'\n';
            }

            erase();
            mvprintw(0,2,"UNIX SYSTEM RESOURCE MONITOR");
            mvprintw(1,2,"Batch F3 | Refresh: %d sec | Sort: %s",refreshSeconds,sortByMemory?"MEMORY":"CPU");
            mvhline(2,0,ACS_HLINE,COLS);
            mvprintw(3,2,"CPU Usage: %6.2f%%  [%s]",s.cpu,level(s.cpu).c_str());
            drawBar(4,2,min(45,COLS-5),s.cpu);
            mvprintw(5,2,"RAM Usage: %7.1f / %7.1f MB  (%5.1f%%)  [%s]",s.memUsed,s.memTotal,s.memTotal?100*s.memUsed/s.memTotal:0,level(s.memTotal?100*s.memUsed/s.memTotal:0).c_str());
            drawBar(6,2,min(45,COLS-5),s.memTotal?100*s.memUsed/s.memTotal:0);
            mvprintw(7,2,"Root Disk: %6.2f / %6.2f GB (%5.1f%%)",s.diskUsed,s.diskTotal,s.diskTotal?100*s.diskUsed/s.diskTotal:0);
            mvhline(8,0,ACS_HLINE,COLS);
            mvprintw(9,2,"PID       PROCESS                    STATE       CPU(%%)    RSS(MB)");
            int row=10;
            int limit=min(12,LINES-row-3);
            for (int i=0;i<(int)processes.size() && i<limit;i++) {
                const auto&p=processes[i];
                mvprintw(row+i,2,"%-9d %-26.26s %-10s %7.2f %10.2f",p.pid,p.name.c_str(),p.state.c_str(),p.cpu,p.memMB);
            }
            mvhline(LINES-3,0,ACS_HLINE,COLS);
            mvprintw(LINES-2,2,"[C] CPU sort  [M] Memory sort  [+/-] Refresh  [L] Log: %s  [Q] Quit",logging?"ON":"OFF");
            refresh();

            for (int i=0;i<refreshSeconds*10 && running;i++) {
                int ch=getch();
                if (ch=='q'||ch=='Q') running=0;
                else if (ch=='c'||ch=='C') sortByMemory=false;
                else if (ch=='m'||ch=='M') sortByMemory=true;
                else if (ch=='+') refreshSeconds=min(10,refreshSeconds+1);
                else if (ch=='-') refreshSeconds=max(1,refreshSeconds-1);
                else if (ch=='l'||ch=='L') logging=!logging;
                usleep(100000);
            }
        }
        if (logFile.is_open()) logFile.close();
        endwin();
    }
};

int main() {
    ResourceMonitor monitor;
    monitor.run();
    return 0;
}
