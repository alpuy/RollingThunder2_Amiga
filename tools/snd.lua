-- Sends one sound command (SND_CMD = group:slot:code, hex) to the sound CPU and logs its YM2151 / C140 writes.
local m=manager.machine; local s=m.devices[':maincpu'].spaces['program']; local a=m.devices[':audiocpu'].spaces['program']
-- several commands: "400:0:28,400:0:16@200" (@frames after the start of the log)
local cmds={}
for x in string.gmatch(os.getenv('SND_CMD'),'[^,]+') do local g,sl,c,t=string.match(x,'(%x+):(%x+):(%x+)@?(%d*)')
  cmds[#cmds+1]={tonumber(g,16),tonumber(sl,16),tonumber(c,16),tonumber(t) or 0} end
local last=tonumber(os.getenv('SND_END') or '900'); local h=io.open(os.getenv('SND_OUT'),'w')
local on=false; local reg=0; local f=0; local t0=0
local prev={}
local function log(k,r,d) if on then
    local key=k..r; if prev[key]==d and not (k=='C' and r&15==5) and not (k=='Y' and r==8) then return end prev[key]=d   -- changes only
    h:write(string.format('%.5f %s %x %x\n',m.time:as_double()-t0,k,r,d)) end end
tap1=a:install_write_tap(0x4000,0x4001,'ym',function(o,d,k) if o&1==0 then reg=d else log('Y',reg,d) end end)
tap2=a:install_write_tap(0x5000,0x6fff,'pcm',function(o,d,k) if o&0x1ff<0x180 then log('C',o&0x1ff,d) end end)
tapr=s:install_write_tap(0x1e4000,0x1e4001,'rst',function(o,d,k) if d&1==1 then s:write_u16(0x460074,0xa6); s:write_u16(0x460076,0) end end)
if os.getenv('SND_SLOTS') then                      -- also log requests the sound CPU makes to itself, and DPRAM reads
  tap3=a:install_write_tap(0x7000,0x7fff,'d',function(o,d,k) if o~=0x77ff and o~=0x77fb then log('W',o,d) end end)
  local seen={} tap4=a:install_read_tap(0x7000,0x7fff,'e',function(o,d,k) if on and seen[o]~=d and o~=0x77ff then seen[o]=d; log('R',o,d) end end)
end
emu.register_frame_done(function()
  f=f+1
  if f<240 then s:write_u16(0x460074,0xa6); if f>152 and f<170 then s:write_u16(0x460076,0) end if s:read_u16(0x460090)&255==8 then s:write_u16(0x460090,0) end end
  if f==5 then m.memory.regions[':slave']:write_u16(0x1156,0x4e75) end          -- game's own commands off
  if f==240 then m.memory.regions[':maincpu']:write_u16(0x4258,0x60fe) end      -- game loop parked
  if f==250 then for _,b in ipairs{0x200,0x400,0x800} do for i=0,7 do s:write_u16(0x460022+b+i*4,0) end end end
  if f==260 then s:write_u16(0x460ff2,tonumber(os.getenv('SND_BANK') or '0',16)) end   -- music bank (0 or 80)
  if f==300 then on=true; t0=m.time:as_double() end
  for _,k in ipairs(cmds) do if f==300+k[4] then s:write_u16(0x460020+k[1]+k[2]*4,k[3]); s:write_u16(0x460022+k[1]+k[2]*4,0x40) end end
  if f==300+last then log('E',0,0); h:close(); m:exit() end
end)
