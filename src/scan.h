#ifndef PC_SCAN_H
#define PC_SCAN_H

/* Recebe o texto (UTF-8) de cada etapa; pode ser NULL. */
typedef void (*scan_progress)(const char *msg);

/* Lê o PC e devolve o JSON (UTF-8, válido até o fim do programa) ou NULL se não conseguiu ler o básico.
   Chamar uma vez só por execução. */
const char *scan_run(scan_progress cb);

/* Depois de scan_run: o JSON do que foi lido, mesmo incompleto (ex.: PC sem placa de vídeo reconhecida). */
const char *scan_partial(void);

#endif
