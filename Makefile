# Makefile
# make           : programı derler (proje)
# make deneyler  : beş deneyi sırayla çalıştırır (yaklaşık 5 dakika)
# make clean     : derleme çıktılarını siler

CC     = gcc
CFLAGS = -Wall -Wextra -g -pthread

SRCS = src/main.c src/config.c src/buffer.c src/producer.c src/consumer.c \
       src/deadlock.c src/stats.c src/common/utils.c
HDRS = src/system.h src/config.h src/buffer.h src/producer.h src/consumer.h \
       src/deadlock.h src/stats.h src/common/utils.h
OBJS = $(SRCS:.c=.o)

all: proje

proje: $(OBJS)
	$(CC) $(CFLAGS) -o proje $(OBJS)

# Bir başlık dosyası değişirse bütün dosyalar yeniden derlenir
%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

# Her deneyin tam çıktısı cikti/ klasörüne yazılır, ekranda yalnızca özeti görünür
deneyler: proje
	@mkdir -p cikti
	@for n in 1 2 3 4 5; do \
		echo ""; \
		echo "##### DENEY $$n (60 sn) #####"; \
		./proje config/deney$$n.conf > cikti/deney$$n.txt || exit 1; \
		sed -n '/=== ÖZET ===/,$$p' cikti/deney$$n.txt; \
	done

clean:
	rm -f proje $(OBJS)

.PHONY: all clean deneyler
