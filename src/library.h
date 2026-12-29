/* Queue links may contain private sharing tokens; persistent storage is local only. */
#define QUEUE_MAX 50
#define HISTORY_MAX 20
typedef struct {char link[URL_CAP],file[200];} Job;
static Job jobs[QUEUE_MAX];
static char recent[HISTORY_MAX][200];
static int queued,records;
static int allowed_job(const char *u,const char *n){
    return (!*n||(valid_name(n)&&!reserved_file(n))) &&
           (!strncmp(u,"http://",7)||!strncmp(u,"https://",8)) &&
           !strpbrk(u,"\r\n ") && strlen(u)<URL_CAP;
}
static int save_queue(void){
 FILE *fp=fopen(ROOT "cola.tmp","wb");if(!fp)return 0;
 int ok=1;
 for(int i=0;i<queued;i++)if(fprintf(fp,"%s\n%s\n",jobs[i].link,jobs[i].file)<0)ok=0;
 if(fclose(fp))ok=0;
 if(ok&&rename(ROOT "cola.tmp",ROOT "cola.txt")==0)return 1;
 if(ok){
  remove(ROOT "cola.bak");
  if(rename(ROOT "cola.txt",ROOT "cola.bak")==0){
   if(rename(ROOT "cola.tmp",ROOT "cola.txt")==0){remove(ROOT "cola.bak");return 1;}
   rename(ROOT "cola.bak",ROOT "cola.txt");
  }
 }
 remove(ROOT "cola.tmp");return 0;
}
static void read_queue(void){
 FILE *fp=fopen(ROOT "cola.txt","rb");if(!fp)fp=fopen(ROOT "cola.bak","rb");if(!fp)return;
 char u[URL_CAP+2],n[202];queued=0;
 while(queued<QUEUE_MAX&&fgets(u,sizeof u,fp)&&fgets(n,sizeof n,fp)){
  if(!strchr(u,'\n')||!strchr(n,'\n'))break;
  u[strcspn(u,"\r\n")]=0;n[strcspn(n,"\r\n")]=0;
  if(!allowed_job(u,n))continue;
  int duplicate=0;for(int i=0;i<queued;i++)if(!strcmp(jobs[i].link,u)||(*n&&!strcasecmp(jobs[i].file,n)))duplicate=1;
  if(!duplicate){strcpy(jobs[queued].link,u);strcpy(jobs[queued++].file,n);}
 }
 fclose(fp);
}
static int enqueue(const char *u,const char *n){
    if(queued>=QUEUE_MAX || !allowed_job(u,n))return 0;
    for(int i=0;i<queued;i++)
        if(!strcmp(jobs[i].link,u)||(*n&&!strcasecmp(jobs[i].file,n)))return 0;
    strcpy(jobs[queued].link,u);
    strcpy(jobs[queued++].file,n);
    if(!save_queue()){queued--;memset(jobs+queued,0,sizeof(Job));return 0;}
    return 1;
}
static void drop_job(int index){
    if(index<0||index>=queued)return;
    queued--;
    memmove(jobs+index,jobs+index+1,(queued-index)*sizeof(Job));
    memset(jobs+queued,0,sizeof(Job));
    (void)save_queue();
}
static void read_history(void){
    FILE *fp=fopen(ROOT "historial.txt","rb");
    records=0;
    if(!fp)return;
    char row[202];
    while(records<HISTORY_MAX && fgets(row,sizeof row,fp)){
        row[strcspn(row,"\r\n")]=0;
        if(valid_name(row)&&!reserved_file(row))strcpy(recent[records++],row);
    }
    fclose(fp);
}
static int remember(const char *file){
    if(records<HISTORY_MAX)records++;
    memmove(recent+1,recent,(records-1)*sizeof recent[0]);
    strcpy(recent[0],file);
    FILE *fp=fopen(ROOT "historial.txt","wb");
    if(!fp)return 0;
    int ok=1;
    for(int i=0;i<records;i++)if(fprintf(fp,"%s\n",recent[i])<0)ok=0;
    return fclose(fp)==0&&ok;
}
