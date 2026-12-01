#ifndef __IAP_H
#define __IAP_H

/* 返回值：0 = 已经跳进 app（正常永不返回）
           非 0 = 拒绝跳转（app 区没有可信镜像） */
int iap_jump_to_app(void);

#endif
