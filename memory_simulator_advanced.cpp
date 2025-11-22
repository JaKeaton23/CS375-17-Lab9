#include <iostream>
#include <vector>
#include <map>
#include <list>
#include <queue>
#include <unordered_map>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <stdexcept>
#include <random>
#include <chrono>
#include <algorithm>


using namespace std;

enum Protection { READ_ONLY, READ_WRITE };

// ------------------------------
// Page Structure
// ------------------------------
struct Page {
    int frame_number = -1;          // -1 = not in memory
    bool present = false;
    Protection protection = READ_WRITE;
    int last_access = 0;            // For LRU
};

// ------------------------------
// Segment Structure
// ------------------------------
struct Segment {
    int base_address;
    int limit;                      // Number of pages
    Protection protection;
    int fault_count = 0;
};

// ------------------------------
// Physical Memory Class
// ------------------------------
class PhysicalMemory {
public:
    int num_frames;
    vector<bool> free_frames;
    queue<int> fifo_queue;          // FIFO Replacement
    list<int> lru_list;             // LRU Replacement
    map<int,int> frame_to_page;     // Tracks which page is in which frame
    bool use_lru;

    PhysicalMemory(int frames, bool lru)
        : num_frames(frames), use_lru(lru) {
        free_frames.assign(frames, true);
    }

    // Allocate a frame to a page
    int allocateFrame(int pageNum, int time) {
        for (int i = 0; i < num_frames; i++) {
            if (free_frames[i]) {
                free_frames[i] = false;
                frame_to_page[i] = pageNum;
                if (use_lru) lru_list.push_back(i);
                else fifo_queue.push(i);
                return i;
            }
        }

        // Replacement needed
        int frame;
        if (use_lru) {
            frame = lru_list.front();
            lru_list.pop_front();
            lru_list.push_back(frame);
        } else {
            frame = fifo_queue.front();
            fifo_queue.pop();
            fifo_queue.push(frame);
        }
        frame_to_page[frame] = pageNum;
        return frame;
    }

    // Free a frame
    void freeFrame(int frame) {
        if (frame >= 0 && frame < num_frames) {
            free_frames[frame] = true;
            frame_to_page.erase(frame);

            if (use_lru) {
                lru_list.remove(frame);
            } else {
                queue<int> temp;
                while (!fifo_queue.empty()) {
                    if (fifo_queue.front() != frame)
                        temp.push(fifo_queue.front());
                    fifo_queue.pop();
                }
                fifo_queue = temp;
            }
        }
    }

    double utilization() const {
        int used = count(free_frames.begin(), free_frames.end(), false);
        return (double)used / num_frames * 100;
    }
};

// ------------------------------
// Page Table Class
// ------------------------------
class PageTable {
public:
    vector<Page> pages;
    int page_size;
    int directory_index;

    PageTable(int numPages, int pageSize, int dirIdx)
        : page_size(pageSize), directory_index(dirIdx) {
        pages.resize(numPages);

        // Random initialization
        for (auto &p : pages) {
            p.present = rand() % 2;
            if (p.present)
                p.frame_number = rand() % 100;
            p.protection = (rand() % 2) ? READ_WRITE : READ_ONLY;
        }
    }

    int getFrameNumber(int pageNum, int time, Protection accessType, PhysicalMemory &physMem) {

        if (pageNum < 0 || pageNum >= pages.size()) {
            throw runtime_error("Page Fault: Invalid page number " + to_string(pageNum));
        }

        if (!pages[pageNum].present) {
            // Allocate frame
            int frame = physMem.allocateFrame(pageNum, time);
            pages[pageNum].frame_number = frame;
            pages[pageNum].present = true;
            pages[pageNum].protection = accessType;
        }

        // Protection check
        if (accessType == READ_WRITE && pages[pageNum].protection == READ_ONLY) {
            throw runtime_error("Protection Violation: Cannot write to read-only page");
        }

        pages[pageNum].last_access = time;

        if (physMem.use_lru) {
            auto it = find(physMem.lru_list.begin(), physMem.lru_list.end(), pages[pageNum].frame_number);
            if (it != physMem.lru_list.end()) physMem.lru_list.erase(it);
            physMem.lru_list.push_back(pages[pageNum].frame_number);
        }

        return pages[pageNum].frame_number;
    }
};
/* ============================================================
   Directory Table (Second-Level Paging)
   ============================================================ */
class DirectoryTable {
public:
    int num_directories;
    int pages_per_directory;
    int page_size;
    vector<PageTable*> tables;

    DirectoryTable(int numDirs, int pagesPerDir, int pageSize)
        : num_directories(numDirs),
          pages_per_directory(pagesPerDir),
          page_size(pageSize)
    {
        for (int i = 0; i < num_directories; i++) {
            tables.push_back(new PageTable(pages_per_directory, page_size, i));
        }
    }

    ~DirectoryTable() {
        for (auto t : tables) delete t;
    }

    PageTable* getTable(int dirIndex) {
        if (dirIndex < 0 || dirIndex >= num_directories) {
            throw runtime_error("Directory Fault: Invalid directory index");
        }
        return tables[dirIndex];
    }
};

/* ============================================================
   TLB (Translation Lookaside Buffer)
   ============================================================ */
class TLB {
public:
    struct Entry {
        int seg, dir, page;
        int frame;
        int last_used;
    };

    int capacity;
    int time_counter = 0;

    list<Entry> entries;

    int hits = 0;
    int misses = 0;

    TLB(int cap) : capacity(cap) {}

    int lookup(int seg, int dir, int page) {
        time_counter++;

        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it->seg == seg && it->dir == dir && it->page == page) {
                hits++;
                it->last_used = time_counter;

                // LRU update: move to back
                Entry updated = *it;
                entries.erase(it);
                entries.push_back(updated);

                return updated.frame;
            }
        }

        misses++;
        return -1; // Not found
    }

    void insert(int seg, int dir, int page, int frame) {
        time_counter++;

        if (entries.size() == capacity) {
            // Evict LRU
            auto lru = entries.begin();
            for (auto it = entries.begin(); it != entries.end(); ++it) {
                if (it->last_used < lru->last_used) lru = it;
            }
            entries.erase(lru);
        }

        entries.push_back({seg, dir, page, frame, time_counter});
    }

    double hitRate() const {
        int total = hits + misses;
        if (total == 0) return 0.0;
        return (double)hits / total * 100.0;
    }
};

/* ============================================================
   Segment Table (Top Level)
   ============================================================ */
class SegmentTable {
public:
    map<int, Segment> segments;
    DirectoryTable* dirTable;
    PhysicalMemory physMem;
    TLB tlb;

    int page_size;
    int time_counter = 0;

    SegmentTable(int numDirs, int pagesPerDir, int pSize,
                 int numFrames, bool useLRU, int tlbSize)
        : page_size(pSize),
          physMem(numFrames, useLRU),
          tlb(tlbSize)
    {
        dirTable = new DirectoryTable(numDirs, pagesPerDir, page_size);

        // Initialize with 3 default segments (as in lab spec)
        segments[0] = {0, 4, READ_WRITE, 0};
        segments[1] = {1000, 8, READ_WRITE, 0};
        segments[2] = {5000, 3, READ_WRITE, 0};
    }

    ~SegmentTable() {
        delete dirTable;
    }

    void addSegment(int id, int base, int limit, Protection prot) {
        segments[id] = {base, limit, prot, 0};
    }

    void removeSegment(int id) {
        if (segments.count(id)) {
            segments.erase(id);
        }
    }

    void printMemoryMap() {
        cout << "\n========== MEMORY MAP ==========\n";
        for (auto &p : physMem.frame_to_page) {
            cout << "Frame " << p.first
                 << " -> Page " << p.second << "\n";
        }
        cout << "=================================\n\n";
    }
    /* ------------------------------------------------------------
       Translate a Logical Address
       ------------------------------------------------------------ */
    long long translateAddress(int seg, int dir, int page,
                               int offset, Protection accessType)
    {
        time_counter++;

        // Segment check
        if (!segments.count(seg)) {
            throw runtime_error("Segment Fault: Segment does not exist");
        }

        Segment &s = segments[seg];

        if (page >= s.limit) {
            s.fault_count++;
            throw runtime_error("Segment Limit Fault: Page out of segment bounds");
        }

        // Directory check
        if (dir >= dirTable->num_directories) {
            throw runtime_error("Directory Fault: Invalid directory");
        }

        // TLB lookup first
        int tlbFrame = tlb.lookup(seg, dir, page);
        if (tlbFrame != -1) {
            // offset check
            if (offset < 0 || offset >= page_size) {
                throw runtime_error("Offset Fault: Offset out of bounds");
            }
            return (long long)tlbFrame * page_size + offset;
        }

        // TLB miss -> full page table walk
        PageTable* pt = dirTable->getTable(dir);

        int frame = pt->getFrameNumber(page, time_counter, accessType, physMem);

        // Offset check
        if (offset < 0 || offset >= page_size) {
            throw runtime_error("Offset Fault: Offset out of bounds");
        }

        // Insert into TLB
        tlb.insert(seg, dir, page, frame);

        return (long long)frame * page_size + offset;
    }

    /* ------------------------------------------------------------
       Batch File Processing
       ------------------------------------------------------------ */
    void processBatchFile(const string& filename) {
        ifstream in(filename);
        ofstream out("batch_results.txt");

        if (!in) throw runtime_error("Could not open batch input file");

        int seg, dir, page, offset, access;

        while (in >> seg >> dir >> page >> offset >> access) {
            try {
                long long phys = translateAddress(seg, dir, page, offset,
                                                  access ? READ_WRITE : READ_ONLY);
                out << "OK " << phys << "\n";
            }
            catch (exception &e) {
                out << "ERR " << e.what() << "\n";
            }
        }
    }

    /* ------------------------------------------------------------
       Random Address Generator
       ------------------------------------------------------------ */
    void generateRandomAddresses(int n) {
        ofstream out("random_results.txt");

        int faults = 0;

        for (int i = 0; i < n; i++) {
            int seg = rand() % segments.size();

            int dir = rand() % dirTable->num_directories;
            int page = rand() % (dirTable->pages_per_directory + 2); // force some errors
            int offset = rand() % (page_size * 2);   // force some errors
            int access = rand() % 2;

            try {
                long long phys = translateAddress(seg, dir, page, offset,
                                                  access ? READ_WRITE : READ_ONLY);
                out << "OK " << phys << "\n";
            }
            catch (exception &e) {
                out << "ERR " << e.what() << "\n";
                faults++;
            }
        }

        out << "\nPage Fault Rate = "
            << (100.0 * faults / n) << "%\n";
    }

    /* ------------------------------------------------------------
       Print Statistics
       ------------------------------------------------------------ */
    void displayStats() {
        int totalFaults = 0;
        for (auto &s : segments) totalFaults += s.second.fault_count;

        cout << "\n========== STATISTICS ==========\n";
        cout << "Segment Fault Count: " << totalFaults << "\n";
        cout << "TLB Hit Rate: " << tlb.hitRate() << "%\n";
        cout << "Physical Memory Utilization: "
             << physMem.utilization() << "%\n";
        cout << "=================================\n\n";
    }
};
/* ============================================================
   MAIN PROGRAM — Interactive Command Loop
   ============================================================ */

int main(int argc, char** argv) {
    srand(time(nullptr));

    // Default configuration
    int numDirectories = 4;
    int pagesPerDirectory = 16;
    int pageSize = 1000;
    int numFrames = 32;
    bool useLRU = true;
    int tlbSize = 8;

    string batchFile = "";
    bool runBatch = false;

    // Parse command-line arguments
    for (int i = 1; i < argc; i++) {
        string arg = argv[i];

        if (arg == "--batch" && i + 1 < argc) {
            batchFile = argv[++i];
            runBatch = true;
        }
        else if (arg == "--frames" && i + 1 < argc) {
            numFrames = stoi(argv[++i]);
        }
        else if (arg == "--tlb" && i + 1 < argc) {
            tlbSize = stoi(argv[++i]);
        }
        else if (arg == "--pagesize" && i + 1 < argc) {
            pageSize = stoi(argv[++i]);
        }
        else if (arg == "--replace" && i + 1 < argc) {
            string policy = argv[++i];
            if (policy == "lru") useLRU = true;
            else if (policy == "fifo") useLRU = false;
            else {
                cerr << "Invalid replacement policy\n";
                return 1;
            }
        }
    }

    // Create the top-level simulator
    SegmentTable sim(
        numDirectories,
        pagesPerDirectory,
        pageSize,
        numFrames,
        useLRU,
        tlbSize
    );

    // If batch mode, run once and exit
    if (runBatch) {
        try {
            sim.processBatchFile(batchFile);
            sim.displayStats();
        }
        catch (exception &e) {
            cerr << "Batch error: " << e.what() << "\n";
        }
        return 0;
    }

    // Interactive mode
    cout << "\n=== Segmented-Paged Memory Simulator ===\n";
    cout << "Commands: add, remove, translate, random, stats, quit\n\n";

    while (true) {
        cout << "> ";
        string cmd;
        cin >> cmd;

        if (cmd == "quit") {
            cout << "Exiting...\n";
            sim.printMemoryMap();
            sim.displayStats();
            break;
        }

        else if (cmd == "add") {
            int id, base, limit;
            string p;
            cout << "Enter: id base limit protection(R/RW): ";
            cin >> id >> base >> limit >> p;

            Protection prot = (p == "R" ? READ_ONLY : READ_WRITE);
            sim.addSegment(id, base, limit, prot);

            cout << "Segment added.\n";
        }

        else if (cmd == "remove") {
            int id;
            cout << "Enter segment id: ";
            cin >> id;

            sim.removeSegment(id);
            cout << "Segment removed.\n";
        }

        else if (cmd == "translate") {
            int s, d, p, off, acc;
            cout << "Enter seg dir page offset access(0=read,1=write): ";
            cin >> s >> d >> p >> off >> acc;

            try {
                long long phys = sim.translateAddress(
                    s, d, p, off,
                    acc ? READ_WRITE : READ_ONLY
                );
                cout << "Physical Address = " << phys << "\n";
            }
            catch (exception &e) {
                cout << "Error: " << e.what() << "\n";
            }
        }

        else if (cmd == "random") {
            int n;
            cout << "How many random addresses? ";
            cin >> n;

            sim.generateRandomAddresses(n);
            cout << "Random results written to random_results.txt\n";
        }

        else if (cmd == "stats") {
            sim.displayStats();
        }

        else {
            cout << "Unknown command.\n";
        }
    }

    return 0;
}
