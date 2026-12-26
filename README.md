# Çok İş Parçacıklı Üretici–Tüketici Sistemi ve Kilitlenme Tespiti

Sakarya Üniversitesi, Bilgisayar Mühendisliği Bölümü
BSM 309 İşletim Sistemleri, 2026–2027 Güz Dönem Projesi

Program, belirli sayıda üretici ve tüketici iş parçacığını sınırlı tamponlar üzerinde
eşzamanlı çalıştırır. Tamponlar bir mutex ve iki semafor ile korunur. Ayrı bir izleme
iş parçacığı bekleme grafını kurar, kilitlenmeleri tespit eder, ekrana yazar ve çözer.
Çalışma sonunda performans özeti yazılır.

## Gereksinimler

- Linux (Ubuntu veya WSL). macOS'ta `sem_init` ve `pthread_mutex_timedlock` çalışmaz.
- `gcc` ve `make` (`sudo apt install build-essential`)

## Derleme ve çalıştırma

```bash
make                          # programı derler
./proje config/ornek.conf     # ödevdeki örnek yapılandırma (20 sn)
make clean                    # derleme çıktılarını siler
```

## Yapılandırma dosyası

| Satır | Anlamı |
|---|---|
| `A[22]` | A tamponu, boyutu 22 |
| `t:20` | Çalışma süresi 20 saniye |
| `P1>A` | P1 üreticisi A tamponuna yazar |
| `A>C1` | C1 tüketicisi A tamponundan okur |
| `B>C3>A` | C3 tüketicisi B'den okur, işler ve A'ya yazar |
| `P1:2` | P1'in aralığı 2 ms |
| `d:1` | Yapay kilitlenme modu (bizim eklememiz, isteğe bağlı, varsayılan 0) |

`//` işaretinden sonrası yorumdur. Önce tamponlar, sonra bağlantılar, sonra süreler yazılır.
En az 3 iş parçacığı gerekir. Hatalı bir satırda program satır numarasını yazar ve durur.

## Deneyler

```bash
make deneyler
```

Beş deney sırayla 60'ar saniye çalışır (yaklaşık 5 dakika). Ekranda özetler görünür, tam
çıktılar `cikti/deney1.txt` ... `cikti/deney5.txt` dosyalarına yazılır.

Karşılıklı dışlamayı çıktı üzerinden kontrol etmek için (`ihlal: 0` yazmalıdır):

```bash
awk '/kilidini aldı/{t=$6;r=$7;if(o[r]!="")bad++;o[r]=t;n++}
     /kilidini bıraktı/{t=$6;r=$7;if(o[r]!=t)bad++;o[r]=""}
     END{print "alma:",n,"ihlal:",bad+0}' cikti/deney2.txt
```

## Klasör yapısı

```
├── Makefile
├── README.md
├── config/              ornek.conf, deney1.conf ... deney5.conf
├── cikti/               deneylerin terminal çıktıları
├── src/
│   ├── main.c           başlatma, süre kontrolü, durdurma
│   ├── system.h         ortak yapılar ve sabitler
│   ├── config.c/.h      yapılandırma ayrıştırıcısı
│   ├── buffer.c/.h      sınırlı tampon ve senkronizasyon
│   ├── producer.c/.h    üretici iş parçacığı
│   ├── consumer.c/.h    tüketici iş parçacığı
│   ├── deadlock.c/.h    bekleme grafı, tespit, kurtarma, izleme
│   ├── stats.c/.h       performans metrikleri
│   └── common/utils.c/.h  zaman, ms bekleme, loglama
└── docs/REPORT.pdf      teknik rapor
```

## Temel alınan ders kodları

- `p2.c`: mutex, `full` ve `empty` semaforları, `producer`, `consumer`, `insert_item`, `remove_item`
- `p7.c`: `usleep` ile milisaniye bekleme
- `mutex_p1.c`: iş parçacığı oluşturma hatalarının kontrolü
- `GfGBankers.java` (Lab 02): tespit algoritmasındaki döngünün biçimi

## Grup

Grup adı: **Grup 51**

| Ad Soyad | Öğrenci No |
|---|---|
| Hamza Missaoui | G231210579 |
| Mahmoud Armash | G201210589 |
| Ayman Shibeika Abdin Mohamed | B231210581 |
