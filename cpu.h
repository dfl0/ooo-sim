#ifndef CPU_H
#define CPU_H

typedef struct CPU CPU;

CPU *cpu_init(const char *filename);
void cpu_reset(CPU *cpu);
void cpu_stop(CPU *cpu);
void cpu_display(const CPU *cpu);
void cpu_pipeline(const CPU *cpu);
void cpu_pipeline_detail(const CPU *cpu);
void cpu_timeline(const CPU *cpu);
void cpu_chart_record(const CPU *cpu);
void cpu_chart_reset(void);
int cpu_kanata(const CPU *cpu, const char *path);
void cpu_show(const CPU *cpu, const char *name);
const char *cpu_dispatch_block_reason(const CPU *cpu);
void cpu_set_mem(CPU *cpu, const char *filename);
void cpu_show_mem(const CPU *cpu, int address);

void cpu_run(CPU *cpu);

int cpu_step(CPU *cpu);

#endif
