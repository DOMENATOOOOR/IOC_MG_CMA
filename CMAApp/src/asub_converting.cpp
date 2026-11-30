#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include <epicsTime.h>
#include "alarm.h"
#include "dbDefs.h"
#include "dbAccess.h"
#include "dbStaticLib.h"
#include "recGbl.h"
#include "devSup.h"
#include "menuYesNo.h"
#include <registryFunction.h>
#include <aSubRecord.h>
#include <epicsExport.h>

typedef struct {
    	int lock_from_coils;
    	int lock_to_coils;
    	double target_c1;
    	double target_c2;
	epicsTimeStamp cmd_time;
} MagnetSync;


static long converting_mea_init(aSubRecord *prec) {
    	return 0;
}

static long converting_mea_process(aSubRecord *prec) {
    	if (!prec->a || !prec->b || !prec->c || !prec->d || !prec->vala || !prec->valb) {
        	return -1;
    	}

    	double c1 = *(double *)prec->a;
    	double c2 = *(double *)prec->b;
    	double cur_cx = *(double *)prec->c;
    	double cur_cy = *(double *)prec->d;

    	if (fabs(c1) > 10.0 || fabs(c2) > 10.0) {
        	*(double *)prec->vala = cur_cx;
        	*(double *)prec->valb = cur_cy;
        	return 0;
    	}

    	double new_cx = (c1 + c2) * 0.70710678;
    	double new_cy = (c1 - c2) * 0.70710678;

    	*(double *)prec->vala = new_cx;
    	*(double *)prec->valb = new_cy;
    	return 0;
}


static long converting_from_coils_init(aSubRecord *prec) {
	MagnetSync *st = (MagnetSync *)calloc(1, sizeof(MagnetSync));
	if (st) {
		epicsTimeGetCurrent(&st->cmd_time);
	}
	prec->dpvt = st;	
	return 0;
}

static long converting_from_coils_process(aSubRecord *prec) {
	if (!prec->a || !prec->b || !prec->c || !prec->d || !prec->vala || !prec->valb) {
		return -1;
	}

	double c1 = *(double *)prec->a;
	double c2 = *(double *)prec->b;
	double cur_cx = *(double *)prec->c;
	double cur_cy = *(double *)prec->d;

	if (fabs(c1) > 10.0 || fabs(c2) > 10.0) {
		*(double *)prec->vala = cur_cx;
		*(double *)prec->valb = cur_cy;
		return 0;
	}

	MagnetSync *st = (MagnetSync *)prec->dpvt;
	if (st && st->lock_from_coils) {
		epicsTimeStamp now;
        	epicsTimeGetCurrent(&now);
        	double elapsed = epicsTimeDiffInSeconds(&now, &st->cmd_time);

        	if (((fabs(c1 - st->target_c1) < 1e-4 && 
                      fabs(c2 - st->target_c2) < 1e-4)) || elapsed > 0.4) {

        	    	st->lock_from_coils = 0;
        	} else {
            		*(double *)prec->vala = cur_cx;
            		*(double *)prec->valb = cur_cy;
            		return 0;
        	}
	}

    	double new_cx = (c1 + c2) * 0.70710678;
    	double new_cy = (c1 - c2) * 0.70710678;
	
	double prev_cx = *(double *)prec->vala;
	double prev_cy = *(double *)prec->valb;

    	if (fabs(new_cx - cur_cx) < 1e-4 && fabs(new_cy - cur_cy) < 1e-4 ||
	   (fabs(new_cx - prev_cx) < 1e-4 && fabs(new_cy - prev_cy) < 1e-4)) {
        	*(double *)prec->vala = cur_cx;
        	*(double *)prec->valb = cur_cy;
        	return 0;
    	}

    	if (st) {
        	st->lock_to_coils = 1;
    	}

    	*(double *)prec->vala = new_cx;
    	*(double *)prec->valb = new_cy;

    	printf("[IOC]: %s Conv Set From Coils -> CX: %f, CY: %f\n", prec->name, new_cx, new_cy);
    	return 0;
}


static long converting_to_coils_init(aSubRecord *prec) {
    char peer_name[PVNAME_STRINGSZ];
    strncpy(peer_name, prec->name, sizeof(peer_name) - 1);
    peer_name[sizeof(peer_name) - 1] = '\0';

    char *colon = strrchr(peer_name, ':');
    if (colon) {
        strcpy(colon + 1, "CalcSetFromCoils");
        DBADDR addr;
        if (dbNameToAddr(peer_name, &addr) == 0 && addr.precord) {
            prec->dpvt = addr.precord->dpvt;
        }
    }
    return 0;
}

static long converting_to_coils_process(aSubRecord *prec) {
    	if (!prec->a || !prec->b || !prec->vala || !prec->valb) {
        	return -1;
    	}

    	double cx = *(double *)prec->a;
    	double cy = *(double *)prec->b;

    	MagnetSync *st = (MagnetSync *)prec->dpvt;

    	if (st && st->lock_to_coils > 0) {
       		st->lock_to_coils++;
        	if (st->lock_to_coils > 2) {
            		st->lock_to_coils = 0;
        		}
		*(double *)prec->vala = (cx + cy) * 0.70710678;
        	*(double *)prec->valb = (cx - cy) * 0.70710678;
        	return 0;
    	}

    	double target_c1 = (cx + cy) * 0.70710678;
    	double target_c2 = (cx - cy) * 0.70710678;

    	if (fabs(target_c1) > 10.0 || fabs(target_c2) > 10.0) {
        	return 0;
    	}

    	if (fabs(target_c1 - *(double *)prec->vala) < 1e-4 && 
	    fabs(target_c2 - *(double *)prec->valb) < 1e-4) {
        	return 0;
    	}

    	if (st) {
        	st->target_c1 = target_c1;
        	st->target_c2 = target_c2;
        	st->lock_from_coils = 1;
    		epicsTimeGetCurrent(&st->cmd_time);
	}

    	*(double *)prec->vala = target_c1;
    	*(double *)prec->valb = target_c2;

    	printf("[IOC]: %s Conv To Coils -> C1: %f, C2: %f\n", prec->name, target_c1, target_c2);
    	return 0;
}

epicsRegisterFunction(converting_mea_init);
epicsRegisterFunction(converting_mea_process);
epicsRegisterFunction(converting_from_coils_init);
epicsRegisterFunction(converting_from_coils_process);
epicsRegisterFunction(converting_to_coils_init);
epicsRegisterFunction(converting_to_coils_process);
