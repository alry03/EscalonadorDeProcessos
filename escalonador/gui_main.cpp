// =================================================================
//  gui_main.cpp
//  Interface grafica (Qt5) do Simulador de Sistemas Operacionais.
//  Requisitos atendidos (Secao 2.2 da especificacao):
//    - Selecao do arquivo CSV de entrada
//    - Definicao do tamanho da Memoria Fisica e Memoria Virtual
//    - Selecao da politica de escalonamento e de substituicao
//      de paginas
// =================================================================

#include "simcore.h"

#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QComboBox>
#include <QFileDialog>
#include <QTableWidget>
#include <QHeaderView>
#include <QTabWidget>
#include <QMessageBox>
#include <QTextEdit>
#include <QAbstractItemView>
#include <QStringList>
#include <QPainter>
#include <QScrollArea>
#include <QFont>
#include <QBrush>
#include <QColor>
#include <QPen>
#include <QRect>
#include <vector>
#include <string>

// =================================================================
//  Widget customizado: desenha a Linha do Tempo (Gantt) da timeline
//  de escalonamento usando QPainter sobre um QWidget.
// =================================================================
class GanttWidget : public QWidget {
public:
    void setTimeline(const std::vector<TimelineEntry>& tl) {
        timeline = tl;
        int total = timeline.empty() ? 1 : timeline.back().end;
        setMinimumSize(std::max(600, total * 18 + 80), 140);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        if (timeline.empty()) return;

        int total_time = timeline.back().end;
        int margin_left = 50;
        int margin_top  = 30;
        int bar_height  = 50;
        double px_per_unit = (double)(width() - margin_left - 20) / std::max(1, total_time);

        // Paleta de cores ciclica para diferenciar processos
        static const QColor palette[] = {
            QColor(66, 135, 245), QColor(245, 130, 66), QColor(66, 245, 152),
            QColor(245, 66, 161), QColor(186, 66, 245), QColor(245, 215, 66),
            QColor(66, 220, 245), QColor(160, 245, 66), QColor(245, 90, 90),
            QColor(120, 120, 245)
        };

        // Eixo do tempo
        painter.setPen(QPen(Qt::gray, 1));
        for (int t = 0; t <= total_time; t += std::max(1, total_time / 20)) {
            int x = margin_left + (int)(t * px_per_unit);
            painter.drawLine(x, margin_top, x, margin_top + bar_height);
            painter.drawText(x - 8, margin_top + bar_height + 16, QString::number(t));
        }

        for (const auto& e : timeline) {
            int x1 = margin_left + (int)(e.start * px_per_unit);
            int x2 = margin_left + (int)(e.end   * px_per_unit);
            int w  = std::max(1, x2 - x1);

            QColor color;
            QString label;
            if (e.process_id == -1) {
                color = QColor(220, 220, 220);
                label = "IDLE";
            } else {
                color = palette[e.process_id % 10];
                label = "P" + QString::number(e.process_id);
            }

            painter.setBrush(color);
            painter.setPen(QPen(Qt::black, 1));
            painter.drawRect(x1, margin_top, w, bar_height);

            if (w > 20) {
                painter.setPen(Qt::black);
                QFont f = painter.font();
                f.setBold(true);
                painter.setFont(f);
                painter.drawText(QRect(x1, margin_top, w, bar_height),
                                  Qt::AlignCenter, label);
            }
        }
    }

private:
    std::vector<TimelineEntry> timeline;
};

// =================================================================
//  Janela principal
// =================================================================
class MainWindow : public QMainWindow {
public:
    MainWindow() {
        setWindowTitle("Simulador de Sistemas Operacionais - Escalonamento e Memoria");
        resize(1100, 750);
        buildUi();
    }

private:
    // --- Widgets de configuracao ---
    QLineEdit*  csvPathEdit;
    QComboBox*  algorithmCombo;
    QSpinBox*   quantumSpin;
    QLabel*     quantumLabel;
    QSpinBox*   pageSizeSpin;
    QSpinBox*   physFramesSpin;
    QSpinBox*   virtFramesSpin;
    QComboBox*  replacementCombo;
    QPushButton* runButton;

    // --- Widgets de saida ---
    QTableWidget* processTable;       // visualizacao do CSV carregado
    GanttWidget*  ganttWidget;
    QTableWidget* schedulerResultTable;
    QLabel*       schedulerSummaryLabel;
    QTableWidget* memoryRequestTable;
    QTableWidget* pageTableWidget;
    QLabel*       memorySummaryLabel;
    QTextEdit*    warningsBox;

    std::vector<Process> loadedProcesses;

    void buildUi() {
        QWidget* central = new QWidget(this);
        setCentralWidget(central);

        QHBoxLayout* mainLayout = new QHBoxLayout(central);

        // ============ Painel esquerdo: configuracao ============
        QWidget* leftPanel = new QWidget;
        leftPanel->setFixedWidth(340);
        QVBoxLayout* leftLayout = new QVBoxLayout(leftPanel);

        // --- Grupo: Entrada de dados ---
        QGroupBox* inputGroup = new QGroupBox("1. Entrada de Dados (CSV)");
        QVBoxLayout* inputLayout = new QVBoxLayout(inputGroup);
        QHBoxLayout* csvRow = new QHBoxLayout();
        csvPathEdit = new QLineEdit();
        csvPathEdit->setPlaceholderText("Nenhum arquivo selecionado...");
        csvPathEdit->setReadOnly(true);
        QPushButton* browseButton = new QPushButton("Selecionar...");
        csvRow->addWidget(csvPathEdit);
        csvRow->addWidget(browseButton);
        inputLayout->addLayout(csvRow);
        leftLayout->addWidget(inputGroup);

        connect(browseButton, &QPushButton::clicked, this, &MainWindow::onBrowseCsv);

        // --- Grupo: Escalonamento ---
        QGroupBox* schedGroup = new QGroupBox("2. Escalonamento de Processos");
        QFormLayout* schedLayout = new QFormLayout(schedGroup);

        algorithmCombo = new QComboBox();
        algorithmCombo->addItem("Round-Robin (RR)");
        algorithmCombo->addItem("SJF Preemptivo (SRTF)");
        algorithmCombo->addItem("Prioridade Preemptiva");
        schedLayout->addRow("Algoritmo:", algorithmCombo);

        quantumLabel = new QLabel("Quantum:");
        quantumSpin  = new QSpinBox();
        quantumSpin->setRange(1, 1000);
        quantumSpin->setValue(2);
        schedLayout->addRow(quantumLabel, quantumSpin);

        leftLayout->addWidget(schedGroup);

        connect(algorithmCombo, static_cast<void(QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
                this, &MainWindow::onAlgorithmChanged);

        // --- Grupo: Memoria ---
        QGroupBox* memGroup = new QGroupBox("3. Gerenciamento de Memoria");
        QFormLayout* memLayout = new QFormLayout(memGroup);

        pageSizeSpin = new QSpinBox();
        pageSizeSpin->setRange(1, 4096);
        pageSizeSpin->setValue(4);
        pageSizeSpin->setSuffix(" MB");
        memLayout->addRow("Tamanho da Pagina:", pageSizeSpin);

        physFramesSpin = new QSpinBox();
        physFramesSpin->setRange(1, 100000);
        physFramesSpin->setValue(8);
        memLayout->addRow("Memoria Fisica (frames):", physFramesSpin);

        virtFramesSpin = new QSpinBox();
        virtFramesSpin->setRange(1, 100000);
        virtFramesSpin->setValue(16);
        memLayout->addRow("Memoria Virtual (frames):", virtFramesSpin);

        replacementCombo = new QComboBox();
        replacementCombo->addItem("FIFO");
        replacementCombo->addItem("LRU");
        replacementCombo->addItem("Otimo");
        memLayout->addRow("Substituicao de Paginas:", replacementCombo);

        leftLayout->addWidget(memGroup);

        // --- Botao de execucao ---
        runButton = new QPushButton("Executar Simulacao");
        runButton->setMinimumHeight(40);
        QFont runFont = runButton->font();
        runFont.setBold(true);
        runButton->setFont(runFont);
        leftLayout->addWidget(runButton);
        connect(runButton, &QPushButton::clicked, this, &MainWindow::onRunSimulation);

        // --- Avisos ---
        QGroupBox* warnGroup = new QGroupBox("Avisos");
        QVBoxLayout* warnLayout = new QVBoxLayout(warnGroup);
        warningsBox = new QTextEdit();
        warningsBox->setReadOnly(true);
        warningsBox->setMaximumHeight(100);
        warnLayout->addWidget(warningsBox);
        leftLayout->addWidget(warnGroup);

        leftLayout->addStretch();
        mainLayout->addWidget(leftPanel);

        // ============ Painel direito: resultados (abas) ============
        QTabWidget* tabs = new QTabWidget();

        // --- Aba: Processos carregados ---
        QWidget* tabProcesses = new QWidget();
        QVBoxLayout* tabProcLayout = new QVBoxLayout(tabProcesses);
        processTable = new QTableWidget(0, 5);
        processTable->setHorizontalHeaderLabels(
            QStringList() << "ID" << "Chegada" << "Burst" << "Prioridade" << "Memoria (MB)");
        processTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        processTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabProcLayout->addWidget(processTable);
        tabs->addTab(tabProcesses, "Processos (CSV)");

        // --- Aba: Linha do tempo (Gantt) ---
        QWidget* tabGantt = new QWidget();
        QVBoxLayout* tabGanttLayout = new QVBoxLayout(tabGantt);
        QScrollArea* ganttScroll = new QScrollArea();
        ganttWidget = new GanttWidget();
        ganttScroll->setWidget(ganttWidget);
        ganttScroll->setWidgetResizable(false);
        tabGanttLayout->addWidget(ganttScroll);
        tabs->addTab(tabGantt, "Linha do Tempo");

        // --- Aba: Resultado do escalonamento ---
        QWidget* tabSched = new QWidget();
        QVBoxLayout* tabSchedLayout = new QVBoxLayout(tabSched);
        schedulerSummaryLabel = new QLabel("Execute a simulacao para ver os resultados.");
        tabSchedLayout->addWidget(schedulerSummaryLabel);
        schedulerResultTable = new QTableWidget(0, 6);
        schedulerResultTable->setHorizontalHeaderLabels(
            QStringList() << "ID" << "Chegada" << "Burst" << "Termino" << "Turnaround" << "Espera");
        schedulerResultTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        schedulerResultTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabSchedLayout->addWidget(schedulerResultTable);
        tabs->addTab(tabSched, "Relatorio de Escalonamento");

        // --- Aba: Fila de requisicoes de memoria ---
        QWidget* tabMemReq = new QWidget();
        QVBoxLayout* tabMemReqLayout = new QVBoxLayout(tabMemReq);
        memorySummaryLabel = new QLabel("Execute a simulacao para ver os resultados.");
        tabMemReqLayout->addWidget(memorySummaryLabel);
        memoryRequestTable = new QTableWidget(0, 5);
        memoryRequestTable->setHorizontalHeaderLabels(
            QStringList() << "Tick" << "Processo" << "Pagina" << "Resultado" << "Custo (ciclos)");
        memoryRequestTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        memoryRequestTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabMemReqLayout->addWidget(memoryRequestTable);
        tabs->addTab(tabMemReq, "Fila de Requisicoes (Memoria)");

        // --- Aba: Tabela de paginas final ---
        QWidget* tabPageTable = new QWidget();
        QVBoxLayout* tabPageTableLayout = new QVBoxLayout(tabPageTable);
        pageTableWidget = new QTableWidget(0, 3);
        pageTableWidget->setHorizontalHeaderLabels(
            QStringList() << "Processo" << "Paginas (espaco virtual)" << "Residentes na Fisica");
        pageTableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        pageTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tabPageTableLayout->addWidget(pageTableWidget);
        tabs->addTab(tabPageTable, "Tabela de Paginas Final");

        mainLayout->addWidget(tabs);

        onAlgorithmChanged(0); // estado inicial do campo de quantum
    }

    // -------------------------------------------------------------
    //  Slots
    // -------------------------------------------------------------

    void onAlgorithmChanged(int index) {
        bool isRR = (index == 0);
        quantumLabel->setVisible(isRR);
        quantumSpin->setVisible(isRR);
    }

    void onBrowseCsv() {
        QString path = QFileDialog::getOpenFileName(
            this, "Selecionar arquivo CSV de processos",
            QString(), "Arquivos CSV (*.csv);;Todos os arquivos (*)");
        if (path.isEmpty()) return;

        csvPathEdit->setText(path);

        try {
            std::vector<std::string> warnings;
            loadedProcesses = read_processes_csv(path.toStdString(), &warnings);
            populateProcessTable(loadedProcesses);

            warningsBox->clear();
            for (const auto& w : warnings)
                warningsBox->append(QString::fromStdString("Aviso: " + w));
            if (warnings.empty())
                warningsBox->append(QString("CSV carregado com sucesso: %1 processo(s).")
                                     .arg((int)loadedProcesses.size()));

        } catch (const std::exception& e) {
            QMessageBox::critical(this, "Erro ao ler CSV", QString::fromStdString(e.what()));
            loadedProcesses.clear();
        }
    }

    void onRunSimulation() {
        if (loadedProcesses.empty()) {
            QMessageBox::warning(this, "Nenhum CSV carregado",
                "Selecione um arquivo CSV valido antes de executar a simulacao.");
            return;
        }

        SimConfig cfg;
        cfg.algorithm   = algorithmCombo->currentIndex() + 1; // 1,2,3
        cfg.quantum     = quantumSpin->value();
        cfg.page_size_mb = pageSizeSpin->value();
        cfg.phys_frames = physFramesSpin->value();
        cfg.virt_frames = virtFramesSpin->value();
        cfg.replacement = replacementCombo->currentIndex() + 1; // 1,2,3

        if (cfg.virt_frames < cfg.phys_frames) {
            QMessageBox::warning(this, "Configuracao invalida",
                "A Memoria Virtual deve ser maior ou igual a Memoria Fisica.");
            return;
        }

        // --- Escalonamento ---
        auto [results, timeline] = run_scheduler(loadedProcesses, cfg);
        ganttWidget->setTimeline(timeline);
        populateSchedulerResults(results, cfg);

        // --- Memoria ---
        MemResult mem = simulate_memory(loadedProcesses, timeline, cfg);
        populateMemoryResults(mem, cfg);
    }

    // -------------------------------------------------------------
    //  Preenchimento de tabelas
    // -------------------------------------------------------------

    void populateProcessTable(const std::vector<Process>& procs) {
        processTable->setRowCount((int)procs.size());
        for (int i = 0; i < (int)procs.size(); ++i) {
            const auto& p = procs[i];
            processTable->setItem(i, 0, new QTableWidgetItem(QString("P%1").arg(p.id)));
            processTable->setItem(i, 1, new QTableWidgetItem(QString::number(p.arrival_time)));
            processTable->setItem(i, 2, new QTableWidgetItem(QString::number(p.burst_time)));
            processTable->setItem(i, 3, new QTableWidgetItem(QString::number(p.priority)));
            processTable->setItem(i, 4, new QTableWidgetItem(QString::number(p.memory_mb)));
        }
    }

    void populateSchedulerResults(const std::vector<ProcessResult>& results, const SimConfig& cfg) {
        schedulerResultTable->setRowCount((int)results.size());
        double total_tat = 0, total_wt = 0;

        for (int i = 0; i < (int)results.size(); ++i) {
            const auto& r = results[i];
            schedulerResultTable->setItem(i, 0, new QTableWidgetItem(QString("P%1").arg(r.id)));
            schedulerResultTable->setItem(i, 1, new QTableWidgetItem(QString::number(r.arrival_time)));
            schedulerResultTable->setItem(i, 2, new QTableWidgetItem(QString::number(r.burst_time)));
            schedulerResultTable->setItem(i, 3, new QTableWidgetItem(QString::number(r.finish_time)));
            schedulerResultTable->setItem(i, 4, new QTableWidgetItem(QString::number(r.turnaround_time)));
            schedulerResultTable->setItem(i, 5, new QTableWidgetItem(QString::number(r.waiting_time)));
            total_tat += r.turnaround_time;
            total_wt  += r.waiting_time;
        }

        int n = (int)results.size();
        QString algoText = QString::fromStdString(algorithm_name(cfg.algorithm));
        if (cfg.algorithm == 1)
            algoText += QString(" (quantum=%1)").arg(cfg.quantum);

        schedulerSummaryLabel->setText(QString(
            "Algoritmo: %1   |   Tempo Medio de Turnaround: %2   |   Tempo Medio de Espera: %3")
            .arg(algoText)
            .arg(n > 0 ? total_tat / n : 0, 0, 'f', 2)
            .arg(n > 0 ? total_wt  / n : 0, 0, 'f', 2));
    }

    void populateMemoryResults(const MemResult& mem, const SimConfig& cfg) {
        // Fila de requisicoes
        int rows = (int)mem.request_log.size();
        memoryRequestTable->setRowCount(rows);
        for (int i = 0; i < rows; ++i) {
            const auto& r = mem.request_log[i];
            memoryRequestTable->setItem(i, 0, new QTableWidgetItem(QString::number(r.time_tick)));
            memoryRequestTable->setItem(i, 1, new QTableWidgetItem(QString("P%1").arg(r.process_id)));
            memoryRequestTable->setItem(i, 2, new QTableWidgetItem(QString::number(r.page_number)));
            QTableWidgetItem* resultItem = new QTableWidgetItem(r.was_fault ? "FAULT" : "HIT");
            resultItem->setForeground(r.was_fault ? QBrush(Qt::red) : QBrush(QColor(0,140,0)));
            memoryRequestTable->setItem(i, 3, resultItem);
            memoryRequestTable->setItem(i, 4, new QTableWidgetItem(QString::number(r.service_time)));
        }

        double rate = mem.total_references > 0
            ? 100.0 * mem.total_page_faults / mem.total_references : 0.0;

        memorySummaryLabel->setText(QString(
            "Politica: %1   |   Pagina: %2 MB   |   Frames Fisicos: %3   |   "
            "Frames Virtuais: %4   |   Referencias: %5   |   Page Faults: %6 (%7%)")
            .arg(QString::fromStdString(replacement_name(cfg.replacement)))
            .arg(cfg.page_size_mb)
            .arg(cfg.phys_frames)
            .arg(cfg.virt_frames)
            .arg(mem.total_references)
            .arg(mem.total_page_faults)
            .arg(rate, 0, 'f', 1));

        // Tabela de paginas final
        pageTableWidget->setRowCount((int)mem.page_tables.size());
        for (int i = 0; i < (int)mem.page_tables.size(); ++i) {
            int pid = mem.page_tables[i].first;
            const auto& pt = mem.page_tables[i].second;
            int resident = 0;
            for (const auto& pte : pt) if (pte.valid) ++resident;

            pageTableWidget->setItem(i, 0, new QTableWidgetItem(QString("P%1").arg(pid)));
            pageTableWidget->setItem(i, 1, new QTableWidgetItem(QString::number((int)pt.size())));
            pageTableWidget->setItem(i, 2, new QTableWidgetItem(QString::number(resident)));
        }
    }
};

// =================================================================
//  main
// =================================================================
int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    return app.exec();
}
