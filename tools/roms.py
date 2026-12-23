import sys,struct
R='/home/user/rt2/rom/'
rd=lambda f:open(R+f,'rb').read()
def inter(a,b):
    a=rd(a);b=rd(b);o=bytearray(len(a)*2);o[0::2]=a;o[1::2]=b;return bytes(o)
master=lambda:inter('rts2_mpr0.11d','rts2_mpr1.13d')
slave=lambda:inter('rts2_spr0.11k','rts2_spr1.13k')
