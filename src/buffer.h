/*
 * buffer.h
 * Sınırlı tampon ve senkronizasyon işlemleri.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include "system.h"

/* Bütün tamponları hazırlar / geri verir */
int init_buffers(void);
void destroy_buffers(void);

/* Dolu ve boş kontrolleri ile ekleme ve çıkarma.
   Dördü de YALNIZCA tamponun mutex'i tutulurken çağrılır. */
int is_full(int b);
int is_empty(int b);
int insert_item(int b, buffer_item item);
int remove_item(int b, buffer_item *item);

/* Tam senkronize ekleme ve alma: w iş parçacığı, b tamponu */
int put_item(int w, int b, buffer_item item);
int take_item(int w, int b, buffer_item *item);

/* Kilit alma ve bırakma (log ve bekleme grafı kayıtlarıyla birlikte) */
void lock_buffer(int w, int b);
int lock_second_buffer(int w, int b);
void unlock_buffer(int w, int b);

/* Program biterken semaforda uyuyan bütün iş parçacıklarını uyandırır */
void wake_all(void);

#endif
