/* One in-flight write. Network callbacks fill the other buffer while the
 * card drains this one. The writer never touches curl or progress counters. */
typedef struct {
    int fd,enabled,failed,quit;
    size_t size;
    uint64_t calls;
    unsigned char *data;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pthread_t thread;
} Writer;
static int store_bytes(Writer *w,const unsigned char *p,size_t n){
    while(n){
        int k=output_write(w->fd,p,n);
        if(k<=0)return 0;
        p+=k;n-=(size_t)k;w->calls++;
    }
    return 1;
}
static void *write_loop(void *arg){
    Writer *w=arg;
    pthread_mutex_lock(&w->lock);
    for(;;){
        while(!w->size && !w->quit)pthread_cond_wait(&w->changed,&w->lock);
        if(!w->size && w->quit)break;
        pthread_mutex_unlock(&w->lock);
        int ok=store_bytes(w,w->data,w->size);
        pthread_mutex_lock(&w->lock);
        if(!ok)w->failed=1;
        w->size=0;
        pthread_cond_signal(&w->changed);
    }
    pthread_mutex_unlock(&w->lock);
    return NULL;
}
static void writer_init(Writer *w,int fd,size_t block_size){
    w->fd=fd;
    w->data=malloc(block_size);
    if(!w->data)return;
    if(pthread_mutex_init(&w->lock,NULL))goto no_mutex;
    if(pthread_cond_init(&w->changed,NULL))goto no_cond;
    pthread_attr_t attr;
    if(!pthread_attr_init(&attr)){
        if(!pthread_attr_setstacksize(&attr,256*1024) &&
           !pthread_create(&w->thread,&attr,write_loop,w))w->enabled=1;
        pthread_attr_destroy(&attr);
    }
    if(w->enabled)return;
    pthread_cond_destroy(&w->changed);
no_cond:
    pthread_mutex_destroy(&w->lock);
no_mutex:
    free(w->data);w->data=NULL;
}
static int writer_put(Writer *w,unsigned char **block,size_t size){
    if(!size)return 1;
    if(!w->enabled)return store_bytes(w,*block,size);
    pthread_mutex_lock(&w->lock);
    while(w->size)pthread_cond_wait(&w->changed,&w->lock);
    int ok=!w->failed;
    if(ok){
        unsigned char *tmp=w->data;
        w->data=*block;*block=tmp;w->size=size;
        pthread_cond_signal(&w->changed);
    }
    pthread_mutex_unlock(&w->lock);
    return ok;
}
static int writer_finish(Writer *w){
    if(w->enabled){
        pthread_mutex_lock(&w->lock);
        w->quit=1;
        pthread_cond_signal(&w->changed);
        pthread_mutex_unlock(&w->lock);
        pthread_join(w->thread,NULL);
        pthread_cond_destroy(&w->changed);
        pthread_mutex_destroy(&w->lock);
        free(w->data);w->data=NULL;w->enabled=0;
    }
    return !w->failed;
}
