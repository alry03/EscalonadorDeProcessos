#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <stdexcept>
#include <queue>
#include <algorithm>
#include <iomanip>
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

static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    size_t end   = s.find_last_not_of(" \t\r\n");
    return (start == std::string::npos) ? "" : s.substr(start, end - start + 1);
}

static std::vector<std::string> split_csv_line(const std::string& line,
                                                char delimiter = ',') {
    std::vector<std::string> fields;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, delimiter))
        fields.push_back(trim(field));
    return fields;
}

std::vector<Process> read_processes_csv(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open())
        throw std::runtime_error("Erro: nao foi possivel abrir o arquivo: " + filepath);

    std::vector<Process> processes;
    std::string line;
    int line_number = 0;

    if (!std::getline(file, line))
        throw std::runtime_error("Erro: arquivo CSV vazio.");

    ++line_number;
    std::vector<std::string> header = split_csv_line(line);
    if (header.size() < 4)
        throw std::runtime_error("Erro: cabecalho CSV invalido. "
                                 "Esperado: arrival_time,burst_time,priority,memory_mb");

    int process_id = 1;
    while (std::getline(file, line)) {
        ++line_number;
        if (trim(line).empty()) continue;

        std::vector<std::string> fields = split_csv_line(line);
        if (fields.size() < 4) {
            std::cerr << "Aviso: linha " << line_number
                      << " ignorada (campos insuficientes).\n";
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
            std::cerr << "Aviso: linha " << line_number
                      << " ignorada (" << e.what() << ").\n";
        }
    }

    if (processes.empty())
        throw std::runtime_error("Erro: nenhum processo valido encontrado no CSV.");

    return processes;
}

// =============================================
//  Menu de configuracao
// =============================================

SimConfig get_user_config() {
    SimConfig cfg;

    std::cout << "\n+======================================+\n";
    std::cout <<   "|   Simulador de Sistemas Operacionais |\n";
    std::cout <<   "+======================================+\n";
    std::cout << "\nEscolha o algoritmo de escalonamento:\n";
    std::cout << "  [1] Round-Robin (RR)\n";
    std::cout << "  [2] SJF Preemptivo\n";
    std::cout << "  [3] Prioridade Preemptiva\n";
    std::cout << "Opcao: ";

    while (!(std::cin >> cfg.algorithm) || cfg.algorithm < 1 || cfg.algorithm > 3) {
        std::cin.clear();
        std::cin.ignore(1000, '\n');
        std::cout << "Opcao invalida. Digite 1, 2 ou 3: ";
    }

    if (cfg.algorithm == 1) {
        std::cout << "Informe o quantum (unidades de tempo): ";
        while (!(std::cin >> cfg.quantum) || cfg.quantum <= 0) {
            std::cin.clear();
            std::cin.ignore(1000, '\n');
            std::cout << "Valor invalido. Digite um inteiro positivo: ";
        }
    }

    // -- Memoria --------------------------------
    std::cout << "\n-- Configuracao de Memoria ------------------------------\n";
    std::cout << "Tamanho da pagina em MB (ex: 4): ";
    while (!(std::cin >> cfg.page_size_mb) || cfg.page_size_mb <= 0) {
        std::cin.clear(); std::cin.ignore(1000, '\n');
        std::cout << "Valor invalido. Digite um inteiro positivo: ";
    }

    std::cout << "Numero de frames na Memoria Fisica: ";
    while (!(std::cin >> cfg.phys_frames) || cfg.phys_frames <= 0) {
        std::cin.clear(); std::cin.ignore(1000, '\n');
        std::cout << "Valor invalido. Digite um inteiro positivo: ";
    }

    std::cout << "Numero de frames na Memoria Virtual: ";
    while (!(std::cin >> cfg.virt_frames) || cfg.virt_frames < cfg.phys_frames) {
        std::cin.clear(); std::cin.ignore(1000, '\n');
        std::cout << "Deve ser >= frames fisicos (" << cfg.phys_frames << "): ";
    }

    std::cout << "\nEscolha a politica de substituicao de paginas:\n";
    std::cout << "  [1] FIFO\n";
    std::cout << "  [2] LRU\n";
    std::cout << "  [3] Otimo\n";
    std::cout << "Opcao: ";
    while (!(std::cin >> cfg.replacement) || cfg.replacement < 1 || cfg.replacement > 3) {
        std::cin.clear(); std::cin.ignore(1000, '\n');
        std::cout << "Opcao invalida. Digite 1, 2 ou 3: ";
    }

    return cfg;
}

// =============================================
//  Algoritmo: Round-Robin
// =============================================

std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
run_round_robin(const std::vector<Process>& procs, int quantum) {

    // Copia com campo de remaining_time
    struct PState {
        int id, arrival_time, burst_time, priority, remaining_time;
    };

    std::vector<PState> states;
    for (const auto& p : procs)
        states.push_back({p.id, p.arrival_time, p.burst_time, p.priority, p.burst_time});

    // Ordena por arrival_time para facilitar a entrada na fila
    std::sort(states.begin(), states.end(),
              [](const PState& a, const PState& b){ return a.arrival_time < b.arrival_time; });

    std::queue<int> ready;           // indices em 'states'
    std::vector<bool> in_queue(states.size(), false);
    std::vector<int> finish_time(states.size(), 0);

    std::vector<TimelineEntry> timeline;
    int clock = 0;
    int arrived = 0;                 // quantos processos ja entraram na fila
    int completed = 0;
    int n = (int)states.size();

    // Adiciona processos que chegam no tempo 0
    while (arrived < n && states[arrived].arrival_time <= clock) {
        ready.push(arrived);
        in_queue[arrived] = true;
        ++arrived;
    }

    while (completed < n) {
        // CPU ociosa se fila vazia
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

        // Verifica se algum processo chega durante este slice
        // (tratamos tick a tick apenas quando ha chegadas no meio do quantum)
        int slice_start = clock;
        int slice_end   = clock + run;

        // Adiciona processos que chegam durante o slice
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
            ready.push(idx);  // volta para o fim da fila
        }

        // Processos que chegam exatamente em clock
        while (arrived < n && states[arrived].arrival_time <= clock) {
            if (!in_queue[arrived]) {
                ready.push(arrived);
                in_queue[arrived] = true;
            }
            ++arrived;
        }
    }

    // Monta resultados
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

    // Ordena resultados por id original para exibicao
    std::sort(results.begin(), results.end(),
              [](const ProcessResult& a, const ProcessResult& b){ return a.id < b.id; });

    return {results, timeline};
}

// =============================================
//  Algoritmo: SJF Preemptivo (SRTF)
// =============================================
//
//  A cada tick, escolhe o processo na fila de prontos
//  com menor remaining_time. Se um novo processo chegar
//  com burst menor que o restante do atual, ele preempta.

std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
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

    int clock = 0;
    int completed = 0;

    // Encontra o tempo minimo de chegada para iniciar o clock
    int min_arrival = states[0].arrival_time;
    for (const auto& s : states)
        if (s.arrival_time < min_arrival) min_arrival = s.arrival_time;
    clock = min_arrival;

    int running_idx = -1;   // indice do processo em execucao
    int slice_start = clock;

    while (completed < n) {
        // Seleciona o processo disponivel com menor remaining_time
        int best = -1;
        for (int i = 0; i < n; ++i) {
            if (states[i].finished || states[i].arrival_time > clock) continue;
            if (best == -1 || states[i].remaining_time < states[best].remaining_time)
                best = i;
        }

        // CPU ociosa: avanca ate a proxima chegada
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

        // Houve preempcao ou troca de processo: fecha slot anterior
        if (best != running_idx) {
            if (running_idx != -1 && clock > slice_start)
                timeline.push_back({slice_start, clock, states[running_idx].id});
            running_idx = best;
            slice_start = clock;
        }

        // Determina ate quando rodar sem interrupcao:
        // proxima chegada que pode preemptar, ou fim do processo
        int next_event = clock + states[best].remaining_time; // termino natural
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
//
//  Igual ao SJF-P, mas o criterio de escolha e a
//  menor prioridade numerica (1 = mais urgente).
//  Empate em prioridade: desempata por menor remaining_time.

std::pair<std::vector<ProcessResult>, std::vector<TimelineEntry>>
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

    int clock = 0;
    int completed = 0;

    int min_arrival = states[0].arrival_time;
    for (const auto& s : states)
        if (s.arrival_time < min_arrival) min_arrival = s.arrival_time;
    clock = min_arrival;

    int running_idx = -1;
    int slice_start = clock;

    while (completed < n) {
        // Seleciona processo disponivel com maior prioridade (menor numero)
        int best = -1;
        for (int i = 0; i < n; ++i) {
            if (states[i].finished || states[i].arrival_time > clock) continue;
            if (best == -1
                || states[i].priority < states[best].priority
                || (states[i].priority == states[best].priority
                    && states[i].remaining_time < states[best].remaining_time))
                best = i;
        }

        // CPU ociosa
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

        // Troca de processo: fecha slot anterior
        if (best != running_idx) {
            if (running_idx != -1 && clock > slice_start)
                timeline.push_back({slice_start, clock, states[running_idx].id});
            running_idx = best;
            slice_start = clock;
        }

        // Roda ate proxima chegada ou termino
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
//    - A memoria virtual tem 'virt_frames' frames no total
//      (inclui os fisicos; o excedente fica em swap).
//    - Cada processo tem uma Tabela de Paginas propria.
//    - A sequencia de referencias de pagina e gerada a partir
//      da linha do tempo do escalonador: a cada tick em que
//      um processo executa, ele acessa paginas de forma ciclica
//      dentro do seu espaco de enderecos.
//    - As tres politicas implementadas operam sobre o conjunto
//      GLOBAL de frames fisicos (todos os processos competem).

struct PageTableEntry {
    int  frame;       // frame fisico (-1 = nao carregada)
    bool valid;       // esta na memoria fisica?
    bool in_virtual;  // esta na memoria virtual (swap)?
};

struct MemResult {
    int total_page_faults;
    int total_references;
    // Tabela de paginas final de cada processo: id -> vetor de entradas
    std::vector<std::pair<int, std::vector<PageTableEntry>>> page_tables;
};

// --- Gerador de sequencia de referencias -----
// Para cada slot da timeline, o processo acessa ceil(run/page_size) paginas
// de forma sequencial ciclica dentro do seu espaco.
static std::vector<std::pair<int,int>> build_reference_string(
        const std::vector<TimelineEntry>& timeline,
        const std::vector<Process>& procs,
        int page_size_mb)
{
    // mapa id -> num_pages do processo
    std::map<int,int> num_pages_map;
    for (const auto& p : procs) {
        int np = (p.memory_mb + page_size_mb - 1) / page_size_mb;
        num_pages_map[p.id] = np;
    }
    // contador de proxima pagina por processo
    std::map<int,int> next_page;
    for (const auto& p : procs) next_page[p.id] = 0;

    // {process_id, page_number}
    std::vector<std::pair<int,int>> refs;
    for (const auto& e : timeline) {
        if (e.process_id == -1) continue;
        int pid  = e.process_id;
        int ticks = e.end - e.start;
        int np   = num_pages_map[pid];
        // uma referencia por tick
        for (int t = 0; t < ticks; ++t) {
            refs.push_back({pid, next_page[pid] % np});
            next_page[pid] = (next_page[pid] + 1) % np;
        }
    }
    return refs;
}

// --- FIFO -------------------------------------
static int run_fifo(
        const std::vector<std::pair<int,int>>& refs,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables)
{
    // frames fisicos: lista em ordem de chegada
    // cada entrada: {process_id, page_number}
    std::queue<std::pair<int,int>> fifo_order;
    // conjunto de paginas nos frames fisicos
    std::set<std::pair<int,int>> in_memory;
    int faults = 0;

    for (const auto& ref : refs) {
        auto key = ref; // {pid, page}
        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            if ((int)in_memory.size() == phys_frames) {
                // remove a mais antiga
                auto victim = fifo_order.front(); fifo_order.pop();
                in_memory.erase(victim);
                // atualiza tabela de paginas da vitima
                for (auto& pt : page_tables)
                    if (pt.first == victim.first && victim.second < (int)pt.second.size()) {
                        pt.second[victim.second].valid = false;
                        pt.second[victim.second].frame = -1;
                    }
            }
            in_memory.insert(key);
            fifo_order.push(key);
            // atualiza tabela de paginas
            for (auto& pt : page_tables)
                if (pt.first == ref.first && ref.second < (int)pt.second.size()) {
                    pt.second[ref.second].valid      = true;
                    pt.second[ref.second].in_virtual = true;
                    pt.second[ref.second].frame      = (int)in_memory.size() - 1;
                }
        }
    }
    return faults;
}

// --- LRU --------------------------------------
static int run_lru(
        const std::vector<std::pair<int,int>>& refs,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables)
{
    // mapa {pid,page} -> timestamp do ultimo uso
    std::map<std::pair<int,int>, int> last_used;
    std::set<std::pair<int,int>> in_memory;
    int faults = 0;

    for (int t = 0; t < (int)refs.size(); ++t) {
        auto key = refs[t];
        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            if ((int)in_memory.size() == phys_frames) {
                // encontra a pagina menos recentemente usada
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
                if (pt.first == refs[t].first && refs[t].second < (int)pt.second.size()) {
                    pt.second[refs[t].second].valid      = true;
                    pt.second[refs[t].second].in_virtual = true;
                    pt.second[refs[t].second].frame      = (int)in_memory.size() - 1;
                }
        }
        last_used[key] = t;
    }
    return faults;
}

// --- Otimo ------------------------------------
static int run_optimal(
        const std::vector<std::pair<int,int>>& refs,
        int phys_frames,
        std::vector<std::pair<int, std::vector<PageTableEntry>>>& page_tables)
{
    std::set<std::pair<int,int>> in_memory;
    int faults = 0;
    int total  = (int)refs.size();

    for (int t = 0; t < total; ++t) {
        auto key = refs[t];
        if (in_memory.find(key) == in_memory.end()) {
            ++faults;
            if ((int)in_memory.size() == phys_frames) {
                // para cada pagina em memoria, encontra o proximo uso
                std::pair<int,int> victim;
                int farthest = -1;
                for (const auto& pg : in_memory) {
                    int next_use = INT32_MAX;
                    for (int f = t + 1; f < total; ++f)
                        if (refs[f] == pg) { next_use = f; break; }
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
                if (pt.first == refs[t].first && refs[t].second < (int)pt.second.size()) {
                    pt.second[refs[t].second].valid      = true;
                    pt.second[refs[t].second].in_virtual = true;
                    pt.second[refs[t].second].frame      = (int)in_memory.size() - 1;
                }
        }
    }
    return faults;
}

// --- Ponto de entrada do modulo de memoria ----
MemResult simulate_memory(
        const std::vector<Process>& procs,
        const std::vector<TimelineEntry>& timeline,
        const SimConfig& cfg)
{
    MemResult result;

    // Inicializa tabelas de paginas (uma por processo)
    for (const auto& p : procs) {
        int np = (p.memory_mb + cfg.page_size_mb - 1) / cfg.page_size_mb;
        std::vector<PageTableEntry> pt(np, {-1, false, false});
        result.page_tables.push_back({p.id, pt});
    }

    // Gera string de referencias
    auto refs = build_reference_string(timeline, procs, cfg.page_size_mb);
    result.total_references = (int)refs.size();

    // Executa a politica escolhida
    if (cfg.replacement == 1)
        result.total_page_faults = run_fifo(refs, cfg.phys_frames, result.page_tables);
    else if (cfg.replacement == 2)
        result.total_page_faults = run_lru(refs, cfg.phys_frames, result.page_tables);
    else
        result.total_page_faults = run_optimal(refs, cfg.phys_frames, result.page_tables);

    return result;
}

// =============================================
//  Relatorio de Memoria
// =============================================

void print_memory_report(const MemResult& mem, const SimConfig& cfg,
                         const std::vector<Process>& procs)
{
    const char* policy_name[] = {"", "FIFO", "LRU", "Otimo"};
    std::cout << "\n-- Relatorio de Memoria (" << policy_name[cfg.replacement]
              << ") ------------------------\n";
    printf("  Tamanho da pagina     : %d MB\n", cfg.page_size_mb);
    printf("  Frames fisicos        : %d\n",    cfg.phys_frames);
    printf("  Frames virtuais       : %d\n",    cfg.virt_frames);
    printf("  Total de referencias  : %d\n",    mem.total_references);
    printf("  Total de Page Faults  : %d\n",    mem.total_page_faults);
    if (mem.total_references > 0)
        printf("  Taxa de Page Faults   : %.1f%%\n",
               100.0 * mem.total_page_faults / mem.total_references);

    std::cout << "\n  Tabela de Paginas por Processo:\n";
    std::cout << "  Processo | Paginas | Em Fisica | Em Virtual\n";
    std::cout << "  ---------+---------+-----------+-----------\n";
    for (const auto& entry : mem.page_tables) {
        int pid = entry.first;
        const auto& pt = entry.second;
        int in_phys = 0, in_virt = 0;
        for (const auto& pte : pt) {
            if (pte.valid)      ++in_phys;
            if (pte.in_virtual) ++in_virt;
        }
        printf("  P%-7d | %7d | %9d | %10d\n",
               pid, (int)pt.size(), in_phys, in_virt);
    }
    std::cout << "\n";
}

// =============================================
//  Relatorio de Escalonamento
// =============================================

void print_timeline(const std::vector<TimelineEntry>& timeline) {
    std::cout << "\n-- Linha do Tempo ---------------------------------------\n";
    for (const auto& e : timeline) {
        if (e.process_id == -1)
            printf("  [%3d - %3d]  IDLE\n", e.start, e.end);
        else
            printf("  [%3d - %3d]  P%d\n", e.start, e.end, e.process_id);
    }
}

void print_report(const std::vector<ProcessResult>& results, const std::string& algo_name) {
    std::cout << "\n-- Relatorio: " << algo_name << " -----------------------------\n";
    std::cout << "  ID  | Chegada | Burst | Termino | Turnaround | Espera\n";
    std::cout << "------+---------+-------+---------+------------+-------\n";

    double total_tat = 0, total_wt = 0;
    for (const auto& r : results) {
        printf("  P%-2d |   %4d  |  %3d  |   %4d  |    %4d    |  %4d\n",
               r.id, r.arrival_time, r.burst_time,
               r.finish_time, r.turnaround_time, r.waiting_time);
        total_tat += r.turnaround_time;
        total_wt  += r.waiting_time;
    }

    int n = (int)results.size();
    std::cout << "---------------------------------------------------------\n";
    printf("  Tempo Medio de Turnaround : %.2f\n", total_tat / n);
    printf("  Tempo Medio de Espera     : %.2f\n", total_wt  / n);
    std::cout << "\n";
}

// =============================================
//  main
// =============================================

int main(int argc, char* argv[]) {
    std::string filepath;

    if (argc >= 2) {
        filepath = argv[1];
    } else {
        std::cout << "Caminho do arquivo CSV: ";
        std::cin >> filepath;
    }

    try {
        std::vector<Process> processes = read_processes_csv(filepath);
        SimConfig config = get_user_config();

        std::vector<ProcessResult> results;
        std::vector<TimelineEntry> timeline;

        if (config.algorithm == 1) {
            std::tie(results, timeline) = run_round_robin(processes, config.quantum);
            print_timeline(timeline);
            print_report(results, "Round-Robin (quantum=" + std::to_string(config.quantum) + ")");
        } else if (config.algorithm == 2) {
            std::tie(results, timeline) = run_sjf_preemptive(processes);
            print_timeline(timeline);
            print_report(results, "SJF Preemptivo (SRTF)");
        } else {
            std::tie(results, timeline) = run_priority_preemptive(processes);
            print_timeline(timeline);
            print_report(results, "Prioridade Preemptiva");
        }

        // -- Simulacao de memoria -------------------
        MemResult mem = simulate_memory(processes, timeline, config);
        print_memory_report(mem, config, processes);

    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }

    return 0;
}