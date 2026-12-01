/* Target integer helper. Uses only 32-bit unsigned arithmetic; compiled by
 * MCC into position-independent i386 code, embedded by the native compiler.
 * No libc, external calls, globals, or absolute addresses. */
void wideop(unsigned *out, int op, int uns,
            unsigned bl, unsigned bh, unsigned al, unsigned ah)
{
    unsigned lo=0,hi=0;
    if(op==1){lo=al+bl;hi=ah+bh+(lo<al);}
    else if(op==2){lo=al-bl;hi=ah-bh-(al<bl);}
    else if(op==3){
        /* Shift/add multiplication modulo 2^64. */
        while(bl||bh){
            if(bl&1u){unsigned old=lo;lo+=al;hi+=ah+(lo<old);}
            bl=(bl>>1)|(bh<<31);bh>>=1;
            ah=(ah<<1)|(al>>31);al<<=1;
        }
    }else if(op==4||op==5){
        /* Restoring long division, keeping the carry out of the remainder. */
        unsigned ql=0,qh=0,rl=0,rh=0;
        int neg_a=!uns&&(ah>>31),neg_b=!uns&&(bh>>31);
        if(neg_a){al=0u-al;ah=~ah+(al==0);}
        if(neg_b){bl=0u-bl;bh=~bh+(bl==0);}
        if(!(bl||bh)){ /* C division by zero is undefined. Force a fault. */
            out[0]=1u/bl;out[1]=0;return;
        }
        for(int i=0;i<64;i++){
            unsigned carry=rh>>31;
            rh=(rh<<1)|(rl>>31);rl=(rl<<1)|(ah>>31);
            ah=(ah<<1)|(al>>31);al<<=1;
            qh=(qh<<1)|(ql>>31);ql<<=1;
            if(carry||rh>bh||(rh==bh&&rl>=bl)){
                unsigned old=rl;rl-=bl;rh-=bh+(old<bl);ql|=1u;
            }
        }
        if(op==4){lo=ql;hi=qh;if(neg_a!=neg_b){lo=0u-lo;hi=~hi+(lo==0);}}
        else {lo=rl;hi=rh;if(neg_a){lo=0u-lo;hi=~hi+(lo==0);}}
    }else if(op==6){lo=al&bl;hi=ah&bh;}
    else if(op==7){lo=al|bl;hi=ah|bh;}
    else if(op==8){lo=al^bl;hi=ah^bh;}
    else if(op==9||op==10){
        unsigned n=bl&63u;
        if(!n){lo=al;hi=ah;}
        else if(op==9){if(n<32){hi=(ah<<n)|(al>>(32-n));lo=al<<n;}else hi=al<<(n-32);}
        else{unsigned sign=!uns&&(ah>>31)?0xffffffffu:0u;
            if(n<32){lo=(al>>n)|(ah<<(32-n));hi=(ah>>n)|(sign<<(32-n));}
            else {lo=n==32?ah:(ah>>(n-32))|(sign<<(64-n));hi=sign;}
        }
    }else{
        int same=al==bl&&ah==bh;
        unsigned x=uns?ah:ah^0x80000000u,y=uns?bh:bh^0x80000000u;
        int lt=x<y||(x==y&&al<bl);
        if(op==11)lo=same;else if(op==12)lo=!same;
        else if(op==13)lo=lt;else if(op==14)lo=lt||same;
        else if(op==15)lo=!lt&&!same;else if(op==16)lo=!lt;
    }
    out[0]=lo;out[1]=hi;
}
