/*
 * producer.c
 * Üretici iş parçacığı.
 *
 * Ders kodu p2.c'deki producer fonksiyonu temel alınmıştır. Rastgele bekleme
 * yerine yapılandırma dosyasındaki aralık kullanılır; sonsuz döngü yerine
 * program durdurulana kadar çalışan bir döngü vardır.
 */
#include <stdlib.h>

#include "producer.h"
#include "buffer.h"
#include "system.h"
#include "common/utils.h"

#define MAX_ITEM 1000       /* üretilen sayılar 0-999 arasındadır */

/*
 * producer: Her aralıkta bir tamsayı üretir ve çıkış tamponuna ekler.
 */
void *producer(void *param)
{
    int w = *(int *)param;              /* bu iş parçacığının indisi */
    Worker *worker = &sys.workers[w];
    buffer_item item;

    while (is_running()) {
        ms_sleep(worker->interval_ms);  /* üretim aralığı */
        item = rand() % MAX_ITEM;       /* yeni öğe üret  */

        /* Senkronizasyonun tamamı put_item içindedir: empty, mutex, full */
        if (put_item(w, worker->output, item) != 0)
            break;                      /* program durduruluyor */
        worker->produced++;
    }
    return NULL;
}
