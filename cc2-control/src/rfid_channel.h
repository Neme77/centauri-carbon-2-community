#ifndef CC2_RFID_CHANNEL_H
#define CC2_RFID_CHANNEL_H
#ifndef CC2_RF_DOWN
#define CC2_RF_DOWN "/tmp/cc2-r418-channel-down"
#endif
#ifndef CC2_RF_UDS
#define CC2_RF_UDS "/tmp/elegoo_uds"
#endif
/* Preserve the journal and distinguish a volatile scan failure from recovery.
 * If tmpfs refused even the diagnostic directory, use the missing ready file
 * only after the native service has established its local socket. Busy and
 * printing phases have a valid ready header with a non-idle phase. */
static int r418_down(int phase){
    struct stat s;
    if(!lstat(CC2_RF_DOWN,&s)||errno!=ENOENT)return 1;
    if(phase!=5||lstat(CC2_RF_UDS,&s)||!S_ISSOCK(s.st_mode))return 0;
    return lstat(CC2_RFID_READY,&s)||!S_ISREG(s.st_mode)||s.st_size!=40||
           s.st_uid!=CC2_RFID_OWNER_UID||s.st_nlink!=1||(s.st_mode&0777)!=0600;
}
#endif
