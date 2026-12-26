/*
 * deadlock.h
 * Bekleme grafı, kilitlenme tespiti, kurtarma ve izleme.
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

/* Graf kenarları (w: iş parçacığı, b: tampon, type: WAIT_...) */
void request_edge(int w, int type, int b);  /* w beklemeye başladı         */
void clear_request(int w);                  /* bekleme kilit almadan bitti */
void assign_edge(int w, int b);             /* w kilidi aldı               */
void release_edge(int b);                   /* kilit bırakılıyor           */

/* w kurban seçildiyse geri alır ve 1 döndürür, seçilmediyse 0 döndürür */
int rollback_if_victim(int w);

/* İzleme iş parçacığı: düzenli aralıklarla kilitlenme arar */
void *monitor(void *param);

#endif
