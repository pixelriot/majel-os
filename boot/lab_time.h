// Local time for logbook entries and the model. The device keeps UTC. Germany
// with its rule for summer time, no time zone files on the device.
#ifndef LAB_TIME_H
#define LAB_TIME_H
#include <stdlib.h>
#include <time.h>
static struct tm local_tm(long utc){
    time_t t=utc;
    struct tm tm;
    setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);
    tzset();
    localtime_r(&t,&tm);
    return tm;
}
// "Wed 2026-12-23 11:20"
static __attribute__((unused)) void local_time(long utc,char out[32]){
    static const char *const day[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    struct tm tm=local_tm(utc);
    snprintf(out,32,"%s %04d-%02d-%02d %02d:%02d",day[tm.tm_wday%7],(tm.tm_year+1900)%10000,(tm.tm_mon+1)%100,tm.tm_mday%100,tm.tm_hour%100,tm.tm_min%100);
}
static __attribute__((unused)) long local_midnight(long utc){
    struct tm tm=local_tm(utc);
    tm.tm_hour=tm.tm_min=tm.tm_sec=0;tm.tm_isdst=-1;
    return mktime(&tm);
}
#endif
