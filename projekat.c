#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <sys/time.h>
#include <time.h>

#define BROJ_RACUNARA 10
#define TRAJANJE_SIMULACIJE 60
#define TRANSMISIJA_MS 10
#define KOLIZIONI_PROZOR 1999
#define MAKS_OKVIRA 6000

struct racunar_t {
    int stanje; // 0 - transmituje, 1 - ceka na novu transmisiju, 2 - ceka na retransmisiju
    int k;      // broj uzastopnih kolizija
};

struct magistrala_t {
    int pt;         // pocetak transmisije u mikrosekundama
    int racunar_id; // id racunara koji je poceo transmisiju; -1 ako je slobodna
    int brojac;     // broj okvira prenetih bez prekida u tekucoj sekundi
};

struct racunar_t racunari[BROJ_RACUNARA];
struct magistrala_t magistrala = {0, -1, 0};

sem_t mutex;
volatile int kraj = 0;
long ukupan_zbir = 0;

int vreme_us(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_usec;
}

void spavaj_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

int eksponencijalno_kasnjenje(int k, unsigned int *seed) {
    int k_ogr = k;
    if (k_ogr > 10) {
        k_ogr = 10;
    }
    int gornja_granica = (1 << k_ogr);
    int broj = rand_r(seed) % gornja_granica;
    return broj * 2;
}

void *racunar_nit(void *arg) {
    int id = *(int *)arg;
    struct racunar_t *r = &racunari[id];
    unsigned int seed = (unsigned int)(time(NULL) ^ (id * 7919));

    while (!kraj) {
        r->stanje = 1;
        int cekanje = 50 + (rand_r(&seed) % 101); /* 50..150 ms */
        spavaj_ms(cekanje);
        if (kraj) {
            break;
        }

        int uspeh = 0;

        while (!uspeh && !kraj) {
            sem_wait(&mutex);
            if (magistrala.racunar_id == -1) { //slobodna magistrala
                magistrala.pt = vreme_us();
                magistrala.racunar_id = id;
                r->stanje = 0;
                sem_post(&mutex);

                spavaj_ms(TRANSMISIJA_MS);

                sem_wait(&mutex);
                if (magistrala.racunar_id == id) {// provera da nije doslo do kolizije
                    magistrala.brojac++;
                    magistrala.racunar_id = -1;
                    magistrala.pt = 0;
                    r->stanje = 1;
                    r->k = 0;
                    uspeh = 1;
                }
                sem_post(&mutex);

            } else { //magistrala zauzeta
                int proteklo = vreme_us() - magistrala.pt;
                if (proteklo < 0) {
                    proteklo += 1000000;
                }

                if (proteklo <= KOLIZIONI_PROZOR) { //kolizija
                    int prvi = magistrala.racunar_id;
                    r->k++;
                    if (prvi >= 0 && prvi < BROJ_RACUNARA) {
                        racunari[prvi].k++;
                        racunari[prvi].stanje = 2;
                    }
                    magistrala.racunar_id = -1;
                    magistrala.pt = 0;
                    r->stanje = 2;
                    sem_post(&mutex);

                    int kasnj = eksponencijalno_kasnjenje(r->k, &seed);
                    spavaj_ms(kasnj);

                } else { //nema kolizije
                    sem_post(&mutex);
                    spavaj_ms(TRANSMISIJA_MS);
                }
            }
        }
    }
    return NULL;
}

void *tajmer_nit(void *arg) {
    int s;
    for (s = 0; s < TRAJANJE_SIMULACIJE && !kraj; s++) {
        sleep(1);
        sem_wait(&mutex);
        ukupan_zbir += magistrala.brojac;
        magistrala.brojac = 0;
        sem_post(&mutex);
    }
    kraj = 1;
    return NULL;
}

int main(void) {
    pthread_t niti[BROJ_RACUNARA];
    pthread_t tajmer;
    int idovi[BROJ_RACUNARA];
    int i;

    sem_init(&mutex, 0, 1);

    for (i = 0; i < BROJ_RACUNARA; i++) {
        racunari[i].stanje = 1;
        racunari[i].k = 0;
        idovi[i] = i;
    }

    pthread_create(&tajmer, NULL, tajmer_nit, NULL);

    for (i = 0; i < BROJ_RACUNARA; i++) {
        pthread_create(&niti[i], NULL, racunar_nit, &idovi[i]);
    }

    pthread_join(tajmer, NULL);

    for (i = 0; i < BROJ_RACUNARA; i++) {
        pthread_join(niti[i], NULL);
    }

    sem_destroy(&mutex);

    double stepen = (double)ukupan_zbir / MAKS_OKVIRA;
    printf("Ukupno preneto okvira: %ld\n", ukupan_zbir);
    printf("Stepen iskoriscenja mreze: %.4f\n", stepen);

    return 0;
}
