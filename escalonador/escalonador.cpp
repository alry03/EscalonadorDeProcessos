#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <stdexcept>
#include <queue>
#include <algorithm>
#include <iomanip>

// ═════════════════════════════════════════════
//  Estruturas
// ═════════════════════════════════════════════

struct Process {
    int id;             // Identificador sequencial (linha do CSV)
    int arrival_time;   // Tempo de Chegada
    int burst_time;     // Tempo de Execução (CPU Burst)
    int priority;       // Prioridade (menor valor = maior prioridade)
    int memory_mb;      // Memória Necessária (em MB)
};

// Resultado calculado após a simulação de cada processo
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
    int algorithm;    // 1=RR, 2=SJF-P, 3=Prioridade-P
    int quantum = 2;  // Apenas para RR
};

// ═════════════════════════════════════════════
//  Utilitários CSV
// ═════════════════════════════════════════════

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

// ═════════════════════════════════════════════
//  Menu de configuração
// ═════════════════════════════════════════════

SimConfig get_user_config() {
    SimConfig cfg;

    std::cout << "\n╔══════════════════════════════════════╗\n";
    std::cout <<   "║   Simulador de Sistemas Operacionais ║\n";
    std::cout <<   "╚══════════════════════════════════════╝\n";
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

    return cfg;
}

// ═════════════════════════════════════════════
//  Algoritmo: Round-Robin
// ═════════════════════════════════════════════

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

    std::queue<int> ready;           // índices em 'states'
    std::vector<bool> in_queue(states.size(), false);
    std::vector<int> finish_time(states.size(), 0);

    std::vector<TimelineEntry> timeline;
    int clock = 0;
    int arrived = 0;                 // quantos processos já entraram na fila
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
        // (tratamos tick a tick apenas quando há chegadas no meio do quantum)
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

    // Ordena resultados por id original para exibição
    std::sort(results.begin(), results.end(),
              [](const ProcessResult& a, const ProcessResult& b){ return a.id < b.id; });

    return {results, timeline};
}

// ═════════════════════════════════════════════
//  Algoritmo: SJF Preemptivo (SRTF)
// ═════════════════════════════════════════════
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

    // Encontra o tempo mínimo de chegada para iniciar o clock
    int min_arrival = states[0].arrival_time;
    for (const auto& s : states)
        if (s.arrival_time < min_arrival) min_arrival = s.arrival_time;
    clock = min_arrival;

    int running_idx = -1;   // índice do processo em execução
    int slice_start = clock;

    while (completed < n) {
        // Seleciona o processo disponível com menor remaining_time
        int best = -1;
        for (int i = 0; i < n; ++i) {
            if (states[i].finished || states[i].arrival_time > clock) continue;
            if (best == -1 || states[i].remaining_time < states[best].remaining_time)
                best = i;
        }

        // CPU ociosa: avança até a próxima chegada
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

        // Houve preempção ou troca de processo: fecha slot anterior
        if (best != running_idx) {
            if (running_idx != -1 && clock > slice_start)
                timeline.push_back({slice_start, clock, states[running_idx].id});
            running_idx = best;
            slice_start = clock;
        }

        // Determina até quando rodar sem interrupção:
        // próxima chegada que pode preemptar, ou fim do processo
        int next_event = clock + states[best].remaining_time; // término natural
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

// ═════════════════════════════════════════════
//  Algoritmo: Prioridade Preemptiva
// ═════════════════════════════════════════════
//
//  Igual ao SJF-P, mas o critério de escolha é a
//  menor prioridade numérica (1 = mais urgente).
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
        // Seleciona processo disponível com maior prioridade (menor número)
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

        // Roda até próxima chegada ou término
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

// ═════════════════════════════════════════════
//  Relatório
// ═════════════════════════════════════════════

void print_timeline(const std::vector<TimelineEntry>& timeline) {
    std::cout << "\n── Linha do Tempo ───────────────────────────────────────\n";
    for (const auto& e : timeline) {
        if (e.process_id == -1)
            printf("  [%3d - %3d]  IDLE\n", e.start, e.end);
        else
            printf("  [%3d - %3d]  P%d\n", e.start, e.end, e.process_id);
    }
}

void print_report(const std::vector<ProcessResult>& results, const std::string& algo_name) {
    std::cout << "\n── Relatorio: " << algo_name << " ─────────────────────────────\n";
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
    std::cout << "─────────────────────────────────────────────────────────\n";
    printf("  Tempo Medio de Turnaround : %.2f\n", total_tat / n);
    printf("  Tempo Medio de Espera     : %.2f\n", total_wt  / n);
    std::cout << "\n";
}

// ═════════════════════════════════════════════
//  main
// ═════════════════════════════════════════════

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

    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }

    return 0;
}