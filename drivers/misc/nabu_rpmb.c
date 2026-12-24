// SPDX-License-Identifier: GPL-2.0
// Nabu test build UFS WLUN adapter for the original qseecomd.
// Rebuild CDBs from scratch. No caller-provided CDB is submitted to the device.
#include <linux/module.h>
#include <linux/namei.h>
#include <linux/miscdevice.h>
#include <linux/pm_runtime.h>
#include <linux/rpmb.h>
#include <linux/unaligned.h>
#include <scsi/sg.h>
#include <scsi/scsi_host.h>
#include <ufs/ufshcd.h>
int ufshcd_query_descriptor_retry(struct ufs_hba *, enum query_opcode,
        enum desc_idn, u8, u8, u8 *, int *);
static struct scsi_device *lu;
static DEFINE_MUTEX(guard);
static struct file *pending;
static struct path daemon;
static bool is_daemon(void)
{
    struct path caller;
    bool ok;
    if (kern_path("/proc/self/exe", LOOKUP_FOLLOW, &caller)) return false;
    ok = d_inode(caller.dentry) == d_inode(daemon.dentry);
    path_put(&caller);
    return ok;
}
static int query(void __user *arg)
{
    struct { u32 op; u8 id, reserved; u16 size; } q;
    struct ufs_hba *hba = shost_priv(lu->host);
    int rc, n = 255;
    u8 *desc;
    if (copy_from_user(&q,arg,sizeof(q))) return -EFAULT;
    if (q.op != UPIU_QUERY_OPCODE_READ_DESC ||
        (q.id != QUERY_DESC_IDN_DEVICE && q.id != QUERY_DESC_IDN_GEOMETRY &&
         q.id != QUERY_DESC_IDN_UNIT)) return -EPERM;
    desc = kzalloc(n,GFP_KERNEL);
    if (!desc) return -ENOMEM;
    rc = pm_runtime_resume_and_get(&hba->ufs_device_wlun->sdev_gendev);
    if (rc >= 0) {
        rc = ufshcd_query_descriptor_retry(hba, q.op, q.id,
             q.id == QUERY_DESC_IDN_UNIT ? UFS_UPIU_RPMB_WLUN : 0, 0,desc,&n);
        ufshcd_rpm_put_sync(hba);
    }
    pr_info("S69 descriptor id=%u rc=%d len=%d\n",q.id,rc,n);
    if (!rc) {
        q.size = min_t(int,q.size,clamp(n,0,255));
        if (copy_to_user(arg,&q,sizeof(q)) || copy_to_user(arg+sizeof(q),desc,q.size)) rc=-EFAULT;
    }
    kfree_sensitive(desc);
    return rc;
}
static int io(struct file *f, void __user *arg)
{
    sg_io_hdr_t h;
    u8 cmd[12]={}, cdb[12]={};
    int rc=-EPERM, type=0;
    bool out;
    unsigned int n;
    struct rpmb_frame *buf;
    if (copy_from_user(&h,arg,sizeof(h))) return -EFAULT;
    if (h.interface_id!='S' || h.iovec_count || h.cmd_len>12 || h.cmd_len<6) return -EINVAL;
    if (copy_from_user(cmd,h.cmdp,h.cmd_len)) return -EFAULT;
    n=h.dxfer_len;
    pr_info_ratelimited("S69 opcode=%x protocol=%x id=%x size=%u\n",cmd[0],cmd[1],get_unaligned_be16(cmd+2),n);
    if (!n || n>65536) return -EINVAL;
    out=cmd[0]==SECURITY_PROTOCOL_OUT;
    if (h.dxfer_direction!=(out?SG_DXFER_TO_DEV:SG_DXFER_FROM_DEV)) return -EINVAL;
    if (cmd[0]==REQUEST_SENSE && n<=255) {
        cdb[0]=REQUEST_SENSE; cdb[4]=n;
    } else {
        if ((!out && cmd[0]!=SECURITY_PROTOCOL_IN) || cmd[1]!=0xec ||
            get_unaligned_be16(cmd+2)!=1 || n%512) return -EPERM;
        cdb[0]=cmd[0]; cdb[1]=0xec; cdb[3]=1;
        put_unaligned_be32(n,cdb+6);
    }
    buf=kzalloc(n,GFP_KERNEL);
    if (!buf) return -ENOMEM;
    if (out) {
        if (copy_from_user(buf,h.dxferp,n)) {rc=-EFAULT;goto done;}
        type=be16_to_cpu(buf->req_resp);
        if (type==RPMB_WRITE_DATA) {
            int frames=n/512;
            if (frames>16) goto done;
            for(int i=0;i<frames;i++)
                if(be16_to_cpu(buf[i].req_resp)!=RPMB_WRITE_DATA ||
                   be16_to_cpu(buf[i].block_count)!=frames) goto done;
            if (!memchr_inv(buf[frames-1].key_mac,0,32)) goto done;
            pr_info("S69 Gatekeeper authenticated request frames=%d\n",frames);
        } else if (type==RPMB_RESULT_READ && pending==f && n==512) {
            /* read the status of the authenticated request */
        } else if (n!=512 || (type!=RPMB_READ_DATA && type!=RPMB_GET_WRITE_COUNTER)) {
            pr_warn_ratelimited("S69 denied unsupported request type=%d\n",type);goto done;
        }
        if (pending && pending!=f) goto done;
    } else if (cdb[0]==SECURITY_PROTOCOL_IN && pending!=f) goto done;
    rc=scsi_execute_cmd(lu,cdb,out?REQ_OP_DRV_OUT:REQ_OP_DRV_IN,buf,n,10*HZ,0,NULL);
    if (cdb[0]!=REQUEST_SENSE) pending=(!rc && out)?f:NULL;
    pr_info_ratelimited("S69 UFS op=%x type=%d rc=%d result=%d\n",cmd[0],type,rc,
        !rc && cmd[0]==SECURITY_PROTOCOL_IN ? be16_to_cpu(buf->result) : -1);
    if (rc) {rc=-EIO;goto done;}
    h.status=h.masked_status=h.msg_status=h.sb_len_wr=0;
    h.host_status=h.driver_status=h.info=h.resid=0;
    if ((!out && copy_to_user(h.dxferp,buf,n)) || copy_to_user(arg,&h,sizeof(h))) rc=-EFAULT;
done:
    kfree_sensitive(buf); return rc;
}
static long ro_ioctl(struct file *f, unsigned int cmd, unsigned long a)
{
    struct sg_scsi_id id={.host_no=lu->host->host_no,.lun=lu->lun,.scsi_type=lu->type};
    void __user *arg=(void __user *)a;
    if (!is_daemon()) return -EACCES;
    if ((!uid_eq(current_euid(),GLOBAL_ROOT_UID) && __kuid_val(current_euid())!=1000) || strcmp(current->group_leader->comm,"qseecomd")) return -EPERM;
    guard(mutex)(&guard);
    switch(cmd) {
    case SCSI_IOCTL_GET_IDLUN: {
        u32 ids[2] = { (lu->lun & 255)<<8, lu->host->unique_id };
        return copy_to_user(arg,ids,sizeof(ids))?-EFAULT:0;
    }
    case SG_GET_SCSI_ID: return copy_to_user(arg,&id,sizeof(id))?-EFAULT:0;
    case 0x5388: return query(arg);
    case SG_IO: return io(f,arg);
    default: pr_info_ratelimited("S69 unknown ioctl=%x\n",cmd);return -ENOTTY;
    }
}
static int release_ro(struct inode *inode,struct file *f)
{
    guard(mutex)(&guard);
    if (pending==f) pending=NULL;
    return 0;
}
static const struct file_operations ops={.owner=THIS_MODULE,.unlocked_ioctl=ro_ioctl,.release=release_ro};
static struct miscdevice ro={.minor=MISC_DYNAMIC_MINOR,.name="sg0",.mode=0600,.fops=&ops};
static int __init init_ro(void)
{
    struct Scsi_Host *host=scsi_host_lookup(0);
    int rc;
    if (!host) return -ENODEV;
    if (host->hostt->proc_name && !strcmp(host->hostt->proc_name,"ufshcd"))
        lu=scsi_device_lookup(host,0,0,0xc144);
    scsi_host_put(host);
    if (!lu) return -ENODEV;
    rc=kern_path("/vendor/bin/qseecomd", LOOKUP_FOLLOW, &daemon);
    if (rc) {scsi_device_put(lu); return rc;}
    rc=misc_register(&ro);
    if (rc) path_put(&daemon);
    if(rc) scsi_device_put(lu);
    return rc;
}
static void __exit exit_ro(void) {misc_deregister(&ro);path_put(&daemon);scsi_device_put(lu);}
module_init(init_ro);
module_exit(exit_ro);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Nabu UFS RPMB adapter for QTI authentication services");
