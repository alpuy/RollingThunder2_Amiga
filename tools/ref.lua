-- Plays the game with scripted input; dumps video state + a snapshot every STEP frames.
local out=os.getenv('REF_OUT'); local step=tonumber(os.getenv('REF_STEP') or '120'); local last=tonumber(os.getenv('REF_END') or '6000')
local m=manager.machine; local s=m.devices[':maincpu'].spaces['program']
-- I/O MCU replacement: its internal ROM is not available, so DPRAM is written here (active high bits).
local function dp(n,v) s:write_u16(0x460000+n*2,v) end
-- REF_KEYS="from-to/period/len:dpram:bits,..."  (hex dpram index and bits)
local keys={}
for a,b,p,l,r,v in string.gmatch(os.getenv('REF_KEYS') or '','(%d+)-(%d+)/(%d+)/(%d+):(%x+):(%x+)') do
  keys[#keys+1]={tonumber(a),tonumber(b),tonumber(p),tonumber(l),tonumber(r,16),tonumber(v,16)} end
local f=0
local ready=false
tapw=s:install_write_tap(0x1e4000,0x1e4001,'rst',function(o,d,m) ready=(d&1)==1; if ready then dp(0x3a,0xa6) end end)
local function dump(name,a,len) local h=io.open(out..'/'..name,'wb'); local t={}
  for x=a,a+len-2,2 do t[#t+1]=string.pack('>I2',s:read_u16(x)&0xffff) end h:write(table.concat(t)); h:close() end
emu.register_frame_done(function()
  f=f+1
  if ready then dp(0x3a,0xa6); if s:read_u16(0x460090)&255==8 then dp(0x48,0) end end
  if ready then
    local d={}
    for i=0,7 do d[i]=0 end
    for _,k in ipairs(keys) do if f>=k[1] and f<k[2] and (f-k[1])%k[3]<k[4] then d[k[5]]=(d[k[5]] or 0)|k[6] end end
    for i,v in pairs(d) do dp(i,v) end
  end
  if f%step==0 then
    local n=string.format('%06d',f)
    dump(n..'.vram',0x400000,0x9000); dump(n..'.ctl',0x420000,0x40); dump(n..'.pal',0x440000,0x10000)
    dump(n..'.spr',0xc00000,0x4000); dump(n..'.gfx',0xc40000,2); dump(n..'.rozc',0xcc0000,0x10); dump(n..'.ram',0x100000,0x10000)
    m.video:snapshot()
    local d={} for i=0,0x5f do d[#d+1]=string.format('%02x',s:read_u16(0x460000+i*2)&255) end
    print(n,string.format('pc %06x sr %04x slave %06x snd %04x',m.devices[':maincpu'].state['CURPC'].value,m.devices[':maincpu'].state['SR'].value,m.devices[':slave'].state['CURPC'].value,m.devices[':audiocpu'].state['CURPC'].value),table.concat(d))
  end
  if f>=last then m:exit() end
end)
