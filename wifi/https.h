#include <openssl/ssl.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

#ifdef GALAXY_API
#include "api.h"
static int use_api;
#endif
#define API_HOST "api.openai.com"
static int https_probe(int fd,time_t now){
    int result=13;
    SSL_CTX *ctx=SSL_CTX_new(TLS_client_method());
    SSL *s=NULL;
    if(!ctx || !SSL_CTX_set_min_proto_version(ctx,TLS1_2_VERSION) ||
       !SSL_CTX_load_verify_locations(ctx,"/etc/ssl/cert.pem",NULL))goto done;
    SSL_CTX_set_verify(ctx,SSL_VERIFY_PEER,NULL);
    s=SSL_new(ctx);
    if(!s || !SSL_set_fd(s,fd) || !SSL_set_tlsext_host_name(s,API_HOST) ||
       !SSL_set1_host(s,API_HOST) || fcntl(fd,F_SETFL,0)<0)goto done;
    X509_VERIFY_PARAM_set_time(SSL_get0_param(s),now);
    int connected=SSL_connect(s);
    long verify=SSL_get_verify_result(s);
    if(verify!=X509_V_OK){
        result=verify==X509_V_ERR_CERT_HAS_EXPIRED || verify==X509_V_ERR_CERT_NOT_YET_VALID ? 14 :
               verify==X509_V_ERR_HOSTNAME_MISMATCH ? 15 : 16;
        goto done;
    }
    if(connected!=1 || !SSL_get0_peer_certificate(s)){result=17;goto done;}
#ifdef GALAXY_API
    if(use_api){result=api_exchange(s);goto done;}
#endif
    static const char request[]="GET /v1/models HTTP/1.1\r\nHost: " API_HOST "\r\nConnection: close\r\n\r\n";
    result=18;
    if(SSL_write(s,request,sizeof request-1)!=sizeof request-1)goto done;
    char line[13];
    for(int used=0;used<sizeof line;){
        int n=SSL_read(s,line+used,sizeof line-used);
        if(n<=0)goto done;
        used+=n;
    }
    if((!memcmp(line,"HTTP/1.1 ",9) || !memcmp(line,"HTTP/1.0 ",9)) && line[12]==' '){
        // A missing API key is intentional. Never follow a redirect or print a body.
        result=!memcmp(line+9,"401",3)?0:19;
    }
done:
    SSL_free(s);
    SSL_CTX_free(ctx);
    return result;
}
