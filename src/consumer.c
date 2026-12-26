/*
 * consumer.c
 * Tüketici iş parçacığı.
 *
 * Ders kodu p2.c'deki consumer fonksiyonu temel alınmıştır. İki çalışma biçimi
 * vardır:
 *
 *   Normal mod (d:0): öğeyi al, işle (bekle), çıkış tamponu varsa oraya koy.
 *       Aynı anda hiçbir zaman iki kilit tutulmaz; bu yüzden kilitlerde "tut ve
 *       bekle" koşulu (slayt 7.15) oluşmaz.
 *
 *   Yapay kilitlenme modu (d:1): çıkış tamponu olan tüketiciler iki kilidi
 *       birden alarak öğe taşır. C1 önce A sonra B, C2 önce B sonra A kilidini
 *       istediği için kilitlenme oluşabilir (slayt 6.25 ve 7.4).
 */
#include <semaphore.h>

#include "consumer.h"
#include "buffer.h"
#include "system.h"
#include "common/utils.h"

#define HOLD_MS 1           /* iki kilit arasında bekleme: kilitlenme olasılığını
                               artırmak için */

/*
 * take_both_tokens: Girişte veri, çıkışta boş yer varsa ikisini de ayırır.
 * İkisi de ayrıldıysa 0, ayrılamadıysa -1 döndürür.
 *
 * Burada iki kilit de tutulduğu için uyuyarak beklenmez (sem_wait yerine
 * sem_trywait). Uyunsaydı hiç kimse bu tamponlara ulaşıp bizi uyandıramazdı.
 */
static int take_both_tokens(int in, int out)
{
    if (sem_trywait(&sys.buffers[in].full) != 0)        /* veri var mı? */
        return -1;
    if (sem_trywait(&sys.buffers[out].empty) != 0) {    /* boş yer var mı? */
        sem_post(&sys.buffers[in].full);                /* yok: veriyi geri ver */
        return -1;
    }
    if (!is_running()) {        /* semaforları wake_all() artırmış olabilir */
        sem_post(&sys.buffers[in].full);        /* ayrılan veriyi geri ver  */
        sem_post(&sys.buffers[out].empty);      /* ayrılan yeri geri ver    */
        return -1;
    }
    return 0;
}

/*
 * transfer_item: Yapay kilitlenme modunda bir öğeyi giriş tamponundan çıkış
 * tamponuna iki kilidi birden tutarak taşır.
 * Taşıma için sıra geldiyse 0, ikinci kilitten vazgeçildiyse -1 döndürür.
 */
static int transfer_item(int w)
{
    Worker *worker = &sys.workers[w];
    int in = worker->input, out = worker->output;
    buffer_item item;

    lock_buffer(w, in);                     /* 1. kilit: tut ...            */
    ms_sleep(HOLD_MS);                      /* diğeri de kendi kilidini alsın */

    if (lock_second_buffer(w, out) != 0) {  /* 2. kilit: ... ve bekle       */
        unlock_buffer(w, in);               /* geri alma: ilk kilidi bırak  */
        return -1;
    }

    /* Kritik bölge: iki tamponun kilidi de bizde */
    if (take_both_tokens(in, out) == 0) {
        if (remove_item(in, &item) != 0) {
            log_line("HATA: %s boş %s tamponundan alma yaptı",
                     worker->name, sys.buffers[in].name);
        } else {
            worker->consumed++;
            log_line("%s, %s tamponundan %d tüketti (%d/%d)", worker->name,
                     sys.buffers[in].name, item,
                     sys.buffers[in].counter, sys.buffers[in].size);

            item = item + 1;                /* öğeyi işle */
            if (insert_item(out, item) != 0) {
                log_line("HATA: %s dolu %s tamponuna ekleme yaptı",
                         worker->name, sys.buffers[out].name);
            } else {
                worker->produced++;
                log_line("%s, %s tamponuna %d üretti (%d/%d)", worker->name,
                         sys.buffers[out].name, item,
                         sys.buffers[out].counter, sys.buffers[out].size);
            }
            sem_post(&sys.buffers[in].empty);   /* girişte bir yer açıldı   */
            sem_post(&sys.buffers[out].full);   /* çıkışa bir öğe eklendi   */
        }
    }

    unlock_buffer(w, out);                  /* kilitler ters sırada bırakılır */
    unlock_buffer(w, in);
    return 0;
}

/*
 * consumer: Tüketici iş parçacığının ana döngüsü.
 */
void *consumer(void *param)
{
    int w = *(int *)param;              /* bu iş parçacığının indisi */
    Worker *worker = &sys.workers[w];
    buffer_item item;

    while (is_running()) {
        if (sys.deadlock_mode && worker->output != NONE) {
            /* Yapay kilitlenme modu. Taşıma yapılamadıysa (-1) aralık kadar
               beklenip yeniden denenir (geri alma, slayt 7.43). */
            transfer_item(w);
            ms_sleep(worker->interval_ms);
            continue;
        }

        /* Normal mod. Senkronizasyon take_item içindedir: full, mutex, empty */
        if (take_item(w, worker->input, &item) != 0)
            break;                      /* program durduruluyor */
        worker->consumed++;

        ms_sleep(worker->interval_ms);  /* hesaplamayı simüle et */

        if (worker->output != NONE) {   /* işlenen öğeyi diğer tampona koy */
            if (put_item(w, worker->output, item + 1) != 0)
                break;                  /* program durduruluyor */
            worker->produced++;
        }
    }
    return NULL;
}
