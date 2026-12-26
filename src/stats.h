/*
 * stats.h
 * Performans metrikleri.
 */
#ifndef STATS_H
#define STATS_H

/* Özet tabloyu yazar. elapsed_ms: ölçülen çalışma süresi (ms).
   Bütün iş parçacıkları bittikten sonra çağrılır. */
void print_summary(double elapsed_ms);

#endif
