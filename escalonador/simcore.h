#ifndef SIMCORE_H
#define SIMCORE_H

// =================================================================
//  simcore.h
//  Nucleo de simulacao (escalonamento + memoria), sem dependencia
//  de terminal. Usado tanto pela versao texto quanto pela GUI Qt.
// =================================================================

#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <stdexcept>
#include <queue>
#include <algorithm>
#include <map>
#include <set>
#include <climits>
#include <cstdint>

// =============================================
//  Estruturas
// =============================================

struct Process {
    int id;             // Identificador sequencial (linha do CSV)
    int arrival_time;   // Tempo de Chegada
    int burst_time;     // Tempo de Execucao (CPU Burst)
    int priority;       // Prioridade (menor valor = maior prioridade)
    int memory_mb;      // Memoria Necessaria (em MB)
};

// Resultado calculado apos a simulacao de cada processo
struct ProcessResult {
    int id;
    int arrival_time;
    int burst_time;
    int finish_time;
    int turnaround_time;  // finish - arrival
    int waiting_time;     // turnaround - burst
};

// Registro de um slot na linha do tempo: [start, end) -> processo id
struct TimelineEntry {
    int start;
    int end;
    int process_id;   // -1 = CPU ociosa
};

struct SimConfig {
    int algorithm;        // 1=RR, 2=SJF-P, 3=Prioridade-P
    int quantum = 2;      // Apenas para RR
    int phys_frames;      // Total de frames na memoria fisica
    int virt_frames;      // Total de frames na memoria virtual
    int page_size_mb = 4; // Tamanho de pagina em MB
    int replacement;      // 1=FIFO, 2=LRU, 3=Otimo
};

// =============================================
//  Utilitarios CSV
// =============================================

inline std::string sim_trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    size_t end   = s.find_last_not_of(" \t\r\n");
    return (start == std::string::npos) ? "" : s.substr(start, end - start + 1);
}

inline std::vector<std::string> sim_split_csv_line(const std::string& line,
                                                     char delimiter = ',') {
    std::vector<std::string> fields;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, delimiter))
        fields.push_back(sim_trim(field));
    return fields;
}

// Le o CSV. Avisos de linhas invalidas sao acumulados em 'warnings'
// (em vez de impressos direto no terminal), para que tanto a versao
// texto quanto a GUI decidam como exibi-los.
inline std::vector<Process> read_processes_csv(const std::string& filepath,
                                                std::vector<std::string>* warnings = nullptr) {
    std::ifstream file(filepath);
    if (!file.is_open())
        throw std::runtime_error("Erro: nao foi possivel abrir o arquivo: " + filepath);

    std::vector<Process> processes;
    std::string line;
    int line_number = 0;

    if (!std::getline(file, line))
        throw std::runtime_error("Erro: arquivo CSV vazio.");

    ++line_number;
    std::vector<std::string> header = sim_split_csv_line(line);
    if (header.size() < 4)
        throw std::runtime_error("Erro: cabecalho CSV invalido. "
                                 "Esperado: arrival_time,burst_time,priority,memory_mb");

    int process_id = 1;
    while (std::getline(file, line)) {
        ++line_number;
        if (sim_trim(line).empty()) continue;

        std::vector<std::string> fields = sim_split_csv_line(line);
        if (fields.size() < 4) {
            if (warnings) warnings->push_back("Linha " + std::to_string(line_number) +
                                               " ignorada (campos insuficientes).");
            continue;
        }

        try {
            Process p;
            p.id           = process_id++;
            p.arrival_time = std::stoi(fields[0]);
            p.burst_time   = std::stoi(fields[1]);
            p.priority     = std::stoi(fields[2]);
            p.memory_mb    = std::stoi(fields[3]);

            if (p.arrival_time < 0)
                throw std::invalid_argument("arrival_time negativo");
            if (p.burst_time <= 0)
                throw std::invalid_argument("burst_time deve ser > 0");
            if (p.memory_mb <= 0)
                throw std::invalid_argument("memory_mb deve ser > 0");

            processes.push_back(p);
        } catch (const std::exception& e) {
            if (warnings) warnings->push_back("Linha " + std::to_string(line_number) +
                                               " ignorada (" + e.what() + ").");
        }
    }

    if (processes.empty())
        throw std::runtime_error("Erro: nenhum processo valido encontrado no CSV.");

    return processes;
}

// =============================================
//  Algoritmo: Round-Robin
// =============================================

inline std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
run_round_robin(const std::vector<Process>& procs, int quantum) {

    struct PState {
        int id, arrival_time, burst_time, priority, remaining_time;
    };

    std::vector<PState> states;
    for (const auto& p : procs)
        states.push_back({p.id, p.arrival_time, p.burst_time, p.priority, p.burst_time});

    std::sort(states.begin(), states.end(),
              [](const PState& a, const PState& b){ return a.arrival_time < b.arrival_time; });

    std::queue<int> ready;
    std::vector<bool> in_queue(states.size(), false);
    std::vector<int> finish_time(states.size(), 0);

    std::vector<TimelineEntry> timeline;
    int clock = 0;
    int arrived = 0;
    int completed = 0;
    int n = (int)states.size();

    while (arrived < n && states[arrived].arrival_time <= clock) {
        ready.push(arrived);
        in_queue[arrived] = true;
        ++arrived;
    }

    while (completed < n) {
        if (ready.empty()) {
            int next_arrival = states[arrived].arrival_time;
            timeline.push_back({clock, next_arrival, -1});
            clock = next_arrival;
            while (arrived < n && states[arrived].arrival_time <= clock) {
                ready.push(arrived);
                in_queue[arrived] = true;
                ++arrived;
            }
            continue;
        }

        int idx = ready.front();
        ready.pop();

        int run = std::min(quantum, states[idx].remaining_time);

        int slice_start = clock;
        int slice_end   = clock + run;

        while (arrived < n && states[arrived].arrival_time < slice_end) {
            if (!in_queue[arrived]) {
                ready.push(arrived);
                in_queue[arrived] = true;
            }
            ++arrived;
        }

        states[idx].remaining_time -= run;
        clock = slice_end;

        timeline.push_back({slice_start, clock, states[idx].id});

        if (states[idx].remaining_time == 0) {
            finish_time[idx] = clock;
            ++completed;
        } else {
            ready.push(idx);
        }

        while (arrived < n && states[arrived].arrival_time <= clock) {
            if (!in_queue[arrived]) {
                ready.push(arrived);
                in_queue[arrived] = true;
            }
            ++arrived;
        }
    }

    std::vector<ProcessResult> results;
    for (int i = 0; i < n; ++i) {
        ProcessResult r;
        r.id             = states[i].id;
        r.arrival_time   = states[i].arrival_time;
        r.burst_time     = states[i].burst_time;
        r.finish_time    = finish_time[i];
        r.turnaround_time = r.finish_time - r.arrival_time;
        r.waiting_time    = r.turnaround_time - r.burst_time;
        results.push_back(r);
    }

    std::sort(results.begin(), results.end(),
              [](const ProcessResult& a, const ProcessResult& b){ return a.id < b.id; });

    return {results, timeline};
}

// =============================================
//  Algoritmo: SJF Preemptivo (SRTF)
// =============================================

inline std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
run_sjf_preemptive(const std::vector<Process>& procs) {

    struct PState {
        int id, arrival_time, burst_time, remaining_time;
        bool finished = false;
    };

    std::vector<PState> states;
    for (const auto& p : procs)
        states.push_back({p.id, p.arrival_time, p.burst_time, p.burst_time});

    int n = (int)states.size();
    std::vector<int> finish_time(n, 0);
    std::vector<TimelineEntry> timeline;

    int clock;
    int completed = 0;

    int min_arrival = states[0].arrival_time;
    for (const auto& s : states)
        if (s.arrival_time < min_arrival) min_arrival = s.arrival_time;
    clock = min_arrival;

    int running_idx = -1;
    int slice_start = clock;

    while (completed < n) {
        int best = -1;
        for (int i = 0; i < n; ++i) {
            if (states[i].finished || states[i].arrival_time > clock) continue;
            if (best == -1 || states[i].remaining_time < states[best].remaining_time)
                best = i;
        }

        if (best == -1) {
            int next = INT32_MAX;
            for (const auto& s : states)
                if (!s.finished && s.arrival_time > clock && s.arrival_time < next)
                    next = s.arrival_time;

            if (running_idx != -1) {
                timeline.push_back({slice_start, clock, states[running_idx].id});
                running_idx = -1;
            }
            timeline.push_back({clock, next, -1});
            clock = next;
            slice_start = clock;
            continue;
        }

        if (best != running_idx) {
            if (running_idx != -1 && clock > slice_start)
                timeline.push_back({slice_start, clock, states[running_idx].id});
            running_idx = best;
            slice_start = clock;
        }

        int next_event = clock + states[best].remaining_time;
        for (const auto& s : states) {
            if (s.finished || s.arrival_time <= clock) continue;
            if (s.arrival_time < next_event)
                next_event = s.arrival_time;
        }

        int run = next_event - clock;
        states[best].remaining_time -= run;
        clock = next_event;

        if (states[best].remaining_time == 0) {
            timeline.push_back({slice_start, clock, states[best].id});
            finish_time[best] = clock;
            states[best].finished = true;
            ++completed;
            running_idx = -1;
            slice_start = clock;
        }
    }

    std::vector<ProcessResult> results;
    for (int i = 0; i < n; ++i) {
        ProcessResult r;
        r.id              = states[i].id;
        r.arrival_time    = states[i].arrival_time;
        r.burst_time      = states[i].burst_time;
        r.finish_time     = finish_time[i];
        r.turnaround_time = r.finish_time - r.arrival_time;
        r.waiting_time    = r.turnaround_time - r.burst_time;
        results.push_back(r);
    }
    std::sort(results.begin(), results.end(),
              [](const ProcessResult& a, const ProcessResult& b){ return a.id < b.id; });

    return {results, timeline};
}

// =============================================
//  Algoritmo: Prioridade Preemptiva
// =============================================

inline std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
run_priority_preemptive(const std::vector<Process>& procs) {

    struct PState {
        int id, arrival_time, burst_time, priority, remaining_time;
        bool finished = false;
    };

    std::vector<PState> states;
    for (const auto& p : procs)
        states.push_back({p.id, p.arrival_time, p.burst_time, p.priority, p.burst_time});

    int n = (int)states.size();
    std::vector<int> finish_time(n, 0);
    std::vector<TimelineEntry> timeline;

    int clock;
    int completed = 0;

    int min_arrival = states[0].arrival_time;
    for (const auto& s : states)
        if (s.arrival_time < min_arrival) min_arrival = s.arrival_time;
    clock = min_arrival;

    int running_idx = -1;
    int slice_start = clock;

    while (completed < n) {
        int best = -1;
        for (int i = 0; i < n; ++i) {
            if (states[i].finished || states[i].arrival_time > clock) continue;
            if (best == -1
                || states[i].priority < states[best].priority
                || (states[i].priority == states[best].priority
                    && states[i].remaining_time < states[best].remaining_time))
                best = i;
        }

        if (best == -1) {
            int next = INT32_MAX;
            for (const auto& s : states)
                if (!s.finished && s.arrival_time > clock && s.arrival_time < next)
                    next = s.arrival_time;

            if (running_idx != -1) {
                timeline.push_back({slice_start, clock, states[running_idx].id});
                running_idx = -1;
            }
            timeline.push_back({clock, next, -1});
            clock = next;
            slice_start = clock;
            continue;
        }

        if (best != running_idx) {
            if (running_idx != -1 && clock > slice_start)
                timeline.push_back({slice_start, clock, states[running_idx].id});
            running_idx = best;
            slice_start = clock;
        }

        int next_event = clock + states[best].remaining_time;
        for (const auto& s : states) {
            if (s.finished || s.arrival_time <= clock) continue;
            if (s.arrival_time < next_event)
                next_event = s.arrival_time;
        }

        int run = next_event - clock;
        states[best].remaining_time -= run;
        clock = next_event;

        if (states[best].remaining_time == 0) {
            timeline.push_back({slice_start, clock, states[best].id});
            finish_time[best] = clock;
            states[best].finished = true;
            ++completed;
            running_idx = -1;
            slice_start = clock;
        }
    }

    std::vector<ProcessResult> results;
    for (int i = 0; i < n; ++i) {
        ProcessResult r;
        r.id              = states[i].id;
        r.arrival_time    = states[i].arrival_time;
        r.burst_time      = states[i].burst_time;
        r.finish_time     = finish_time[i];
        r.turnaround_time = r.finish_time - r.arrival_time;
        r.waiting_time    = r.turnaround_time - r.burst_time;
        results.push_back(r);
    }
    std::sort(results.begin(), results.end(),
              [](const ProcessResult& a, const ProcessResult& b){ return a.id < b.id; });

    return {results, timeline};
}

// =============================================
//  Gerenciamento de Memoria
// =============================================
//
//  Modelo:
//    - A memoria fisica tem 'phys_frames' frames.
//    - A memoria virtual tem 'virt_frames' frames no total.
//    - Cada processo tem uma Tabela de Paginas propria; toda
//      pagina pertence ao espaco virtual desde a criacao da
//      tabela (in_virtual = true sempre). Apenas 'valid'/'frame'
//      mudam, indicando presenca atual na memoria fisica.
//    - As tres politicas operam sobre o conjunto GLOBAL de
//      frames fisicos (todos os processos competem).

struct PageTableEntry {
    int  frame;
    bool valid;
    bool in_virtual;
};

// Fila de Requisicoes de Memoria: cada acesso gerado pela timeline
// do escalonador entra como uma requisicao, atendida em ordem FIFO.
struct MemoryRequest {
    int  process_id;
    int  page_number;
    int  time_tick;
    bool was_fault;
    int  service_time;
};

struct MemResult {
    int total_page_faults;
    int total_references;
    std::vector<MemoryRequest> request_log;
    std::vector<std::pair<int, std::vector<PageTableEntry>>> page_tables;
};

static const int SIM_HIT_SERVICE_COST   = 1;
static const int SIM_FAULT_SERVICE_COST = 10;

inline std::queue<MemoryRequest> build_request_queue(
        const std::vector<TimelineEntry>& timeline,
        const std::vector<Process>& procs,
        int page_size_mb)
{
    std::map<int,int> num_pages_map;
    for (const auto& p : procs) {
        int np = (p.memory_mb + page_size_mb - 1) / page_size_mb;
        num_pages_map[p.id] = np;
    }
    std::map<int,int> next_page;
    for (const auto& p : procs) next_page[p.id] = 0;

    std::queue<MemoryRequest> q;
    for (const auto& e : timeline) {
        if (e.process_id == -1) continue;
        int pid   = e.process_id;
        int ticks = e.end - e.start;
        int np    = num_pages_map[pid];
        for (int t = 0; t < ticks; ++t) {
            MemoryRequest req;
            req.process_id  = pid;
            req.page_number = next_page[pid] % np;
            req.time_tick    = e.start + t;
            req.was_fault     = false;
            req.service_time = 0;
            q.push(req);
            next_page[pid] = (next_page[pid] + 1) % np;
        }
    }
    return q;
}

inline int run_fifo(
        std::queue<MemoryRequest> requests,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables,
        std::vector<MemoryRequest>& log)
{
    std::queue<std::pair<int,int>> fifo_order;
    std::set<std::pair<int,int>> in_memory;
    int faults = 0;

    while (!requests.empty()) {
        MemoryRequest req = requests.front();
        requests.pop();

        std::pair<int,int> key = {req.process_id, req.page_number};

        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            req.was_fault    = true;
            req.service_time = SIM_FAULT_SERVICE_COST;

            if ((int)in_memory.size() == phys_frames) {
                auto victim = fifo_order.front(); fifo_order.pop();
                in_memory.erase(victim);
                for (auto& pt : page_tables)
                    if (pt.first == victim.first && victim.second < (int)pt.second.size()) {
                        pt.second[victim.second].valid = false;
                        pt.second[victim.second].frame = -1;
                    }
            }
            in_memory.insert(key);
            fifo_order.push(key);
            for (auto& pt : page_tables)
                if (pt.first == key.first && key.second < (int)pt.second.size()) {
                    pt.second[key.second].valid = true;
                    pt.second[key.second].frame = (int)in_memory.size() - 1;
                }
        } else {
            req.was_fault    = false;
            req.service_time = SIM_HIT_SERVICE_COST;
        }

        log.push_back(req);
    }
    return faults;
}

inline int run_lru(
        std::queue<MemoryRequest> requests,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables,
        std::vector<MemoryRequest>& log)
{
    std::map<std::pair<int,int>, int> last_used;
    std::set<std::pair<int,int>> in_memory;
    int faults = 0;
    int t = 0;

    while (!requests.empty()) {
        MemoryRequest req = requests.front();
        requests.pop();

        std::pair<int,int> key = {req.process_id, req.page_number};

        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            req.was_fault    = true;
            req.service_time = SIM_FAULT_SERVICE_COST;

            if ((int)in_memory.size() == phys_frames) {
                std::pair<int,int> victim;
                int oldest = INT32_MAX;
                for (const auto& pg : in_memory)
                    if (last_used[pg] < oldest) { oldest = last_used[pg]; victim = pg; }
                in_memory.erase(victim);
                for (auto& pt : page_tables)
                    if (pt.first == victim.first && victim.second < (int)pt.second.size()) {
                        pt.second[victim.second].valid = false;
                        pt.second[victim.second].frame = -1;
                    }
            }
            in_memory.insert(key);
            for (auto& pt : page_tables)
                if (pt.first == key.first && key.second < (int)pt.second.size()) {
                    pt.second[key.second].valid = true;
                    pt.second[key.second].frame = (int)in_memory.size() - 1;
                }
        } else {
            req.was_fault    = false;
            req.service_time = SIM_HIT_SERVICE_COST;
        }

        last_used[key] = t++;
        log.push_back(req);
    }
    return faults;
}

inline int run_optimal(
        std::queue<MemoryRequest> requests,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables,
        std::vector<MemoryRequest>& log)
{
    std::vector<std::pair<int,int>> upcoming;
    {
        std::queue<MemoryRequest> tmp = requests;
        while (!tmp.empty()) {
            upcoming.push_back({tmp.front().process_id, tmp.front().page_number});
            tmp.pop();
        }
    }

    std::set<std::pair<int,int>> in_memory;
    int faults = 0;
    int total  = (int)upcoming.size();
    int t = 0;

    while (!requests.empty()) {
        MemoryRequest req = requests.front();
        requests.pop();

        std::pair<int,int> key = {req.process_id, req.page_number};

        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            req.was_fault    = true;
            req.service_time = SIM_FAULT_SERVICE_COST;

            if ((int)in_memory.size() == phys_frames) {
                std::pair<int,int> victim;
                int farthest = -1;
                for (const auto& pg : in_memory) {
                    int next_use = INT32_MAX;
                    for (int f = t + 1; f < total; ++f)
                        if (upcoming[f] == pg) { next_use = f; break; }
                    if (next_use > farthest) { farthest = next_use; victim = pg; }
                }
                in_memory.erase(victim);
                for (auto& pt : page_tables)
                    if (pt.first == victim.first && victim.second < (int)pt.second.size()) {
                        pt.second[victim.second].valid = false;
                        pt.second[victim.second].frame = -1;
                    }
            }
            in_memory.insert(key);
            for (auto& pt : page_tables)
                if (pt.first == key.first && key.second < (int)pt.second.size()) {
                    pt.second[key.second].valid = true;
                    pt.second[key.second].frame = (int)in_memory.size() - 1;
                }
        } else {
            req.was_fault    = false;
            req.service_time = SIM_HIT_SERVICE_COST;
        }

        log.push_back(req);
        ++t;
    }
    return faults;
}

inline MemResult simulate_memory(
        const std::vector<Process>& procs,
        const std::vector<TimelineEntry>& timeline,
        const SimConfig& cfg)
{
    MemResult result;

    for (const auto& p : procs) {
        int np = (p.memory_mb + cfg.page_size_mb - 1) / cfg.page_size_mb;
        std::vector<PageTableEntry> pt(np, {-1, false, true});
        result.page_tables.push_back({p.id, pt});
    }

    std::queue<MemoryRequest> requests = build_request_queue(timeline, procs, cfg.page_size_mb);
    result.total_references = (int)requests.size();

    if (cfg.replacement == 1)
        result.total_page_faults = run_fifo(requests, cfg.phys_frames, result.page_tables, result.request_log);
    else if (cfg.replacement == 2)
        result.total_page_faults = run_lru(requests, cfg.phys_frames, result.page_tables, result.request_log);
    else
        result.total_page_faults = run_optimal(requests, cfg.phys_frames, result.page_tables, result.request_log);

    return result;
}

// =============================================
//  Funcao de conveniencia: roda o algoritmo certo
// =============================================

inline std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
run_scheduler(const std::vector<Process>& procs, const SimConfig& cfg) {
    if (cfg.algorithm == 1)
        return run_round_robin(procs, cfg.quantum);
    else if (cfg.algorithm == 2)
        return run_sjf_preemptive(procs);
    else
        return run_priority_preemptive(procs);
}

inline std::string algorithm_name(int algorithm) {
    switch (algorithm) {
        case 1: return "Round-Robin";
        case 2: return "SJF Preemptivo (SRTF)";
        case 3: return "Prioridade Preemptiva";
        default: return "Desconhecido";
    }
}

inline std::string replacement_name(int replacement) {
    switch (replacement) {
        case 1: return "FIFO";
        case 2: return "LRU";
        case 3: return "Otimo";
        default: return "Desconhecido";
    }
}

#endif // SIMCORE_H
