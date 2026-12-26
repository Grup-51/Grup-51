/*
 * system.h
 * Bütün modüllerin ortak kullandığı sabitler ve veri yapıları.
 *
 * Ders kodu p2.c temel alınmıştır: p2.c'deki tek tampon, mutex, full, empty ve
 * counter burada Buffer yapısında toplanmıştır. Böylece birden fazla tampon
 * (A, B ...) aynı kodla kullanılabilir.
 *
 * HANGİ VERİYİ HANGİ KİLİT KORUR?
 * ---------------------------------------------------------------------------
 *  items, in, out, counter,          o tamponun kendi mutex'i
 *  inserted, removed
 *
 *  owner, contention, wait_type,     deadlock.c içindeki tek graph_mutex
 *  wait_buffer, wait_start,
 *  blocked_ms, victim, rollbacks,
 *  deadlock_count, first_deadlock_ms
 *
 *  running bayrağı                   main.c içindeki running_mutex
 *                                    (yalnızca is_running() ile okunur)
 *
 *  produced, consumed                kilit gerekmez: yalnızca kendi iş parçacığı
 *                                    yazar, main ise pthread_join'den sonra okur
 *
 *  name, size, input, output,        kilit gerekmez: iş parçacıkları başlamadan
 *  interval_ms, run_seconds ...      önce yazılır, sonra yalnızca okunur
 * ---------------------------------------------------------------------------
 * graph_mutex her zaman EN SON alınır ve çok kısa tutulur. graph_mutex tutulurken
 * başka bir kilit ya da semafor beklenmez. Bu yüzden graph_mutex'in kendisi bir
 * kilitlenmeye katılamaz.
 */
#ifndef SYSTEM_H
#define SYSTEM_H

#include <pthread.h>
#include <semaphore.h>

#define MAX_BUFFERS 10      /* en fazla tampon sayısı                    */
#define MAX_THREADS 64      /* en fazla iş parçacığı sayısı              */
#define NAME_LEN    16      /* ad uzunluğu (sondaki '\0' dahil)          */
#define NONE        -1      /* "yok" anlamındaki indis                   */

typedef int buffer_item;    /* ders kodundaki buffer.h ile aynı          */

/* Bir iş parçacığının o anda neyi beklediği (istek kenarının türü) */
enum {
    WAIT_NONE,              /* beklemiyor                                */
    WAIT_LOCK,              /* tamponun kilidini bekliyor                */
    WAIT_EMPTY,             /* boş yer bekliyor (tampon dolu)            */
    WAIT_FULL               /* veri bekliyor (tampon boş)                */
};

/* Sınırlı tampon: p2.c'deki global değişkenlerin bir yapıda toplanmış hâli */
typedef struct {
    char name[NAME_LEN];    /* tamponun adı: A, B ...                    */
    int size;               /* tampon boyutu                             */
    buffer_item *items;     /* öğelerin tutulduğu dizi                   */
    int in, out, counter;   /* dairesel tampon (slayt 3.37-3.39)         */
    pthread_mutex_t mutex;  /* kritik bölge kilidi                       */
    sem_t full, empty;      /* dolu ve boş yer sayısı                    */
    long inserted, removed; /* tutarlılık kontrolü için sayaçlar         */
    int owner;              /* kilidi tutan iş parçacığı veya NONE       */
    long contention;        /* kilit başkasındayken gelen istek sayısı   */
} Buffer;

/* Bir üretici ya da tüketici iş parçacığı */
typedef struct {
    char name[NAME_LEN];    /* iş parçacığının adı: P1, C3 ...           */
    int input, output;      /* okuduğu ve yazdığı tampon indisi veya NONE*/
    int interval_ms;        /* üretim aralığı / tüketim süresi (ms)      */
    pthread_t tid;          /* pthread kimliği                           */
    long produced;          /* ürettiği öğe sayısı                       */
    long consumed;          /* tükettiği öğe sayısı                      */
    double blocked_ms;      /* toplam bloke süresi (ms)                  */
    int wait_type;          /* şu an neyi bekliyor (WAIT_...)            */
    int wait_buffer;        /* hangi tamponda bekliyor                   */
    double wait_start;      /* beklemenin başladığı an (ms)              */
    int victim;             /* 1 ise kilitlenmede kurban seçildi         */
    int rollbacks;          /* kaç kez geri alındı                       */
} Worker;

/* Sistemin tamamı */
typedef struct {
    Buffer buffers[MAX_BUFFERS];
    int buffer_count;
    Worker workers[MAX_THREADS];
    int worker_count;
    int run_seconds;            /* t: çalışma süresi (sn)                */
    int deadlock_mode;          /* d: 1 ise yapay kilitlenme modu        */
    long deadlock_count;        /* tespit edilen kilitlenme sayısı       */
    double first_deadlock_ms;   /* ilk kilitlenmenin zamanı (ms)         */
} System;

extern System sys;              /* main.c içinde tanımlıdır              */

/* Program çalışıyorsa 1, durduruluyorsa 0 döndürür (main.c) */
int is_running(void);

#endif
