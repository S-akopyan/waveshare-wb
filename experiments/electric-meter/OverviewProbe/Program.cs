using System.Net.Http.Headers;
using System.Diagnostics;
using System.Text.Json;
using System.Security.Cryptography;
using Waveshare.Companion;
using Waveshare.Core;
var settings=WifiSettings.Load()??throw new Exception("No pairing");
var configured=WidgetProfileStore.Load(settings.DeviceId)??throw new Exception("No saved profile");
if(args.FirstOrDefault()=="export"){
 var cards=configured.Profile.Cards.Select(c=>new{id=c.Id,parent=c.Parent,kind=c.Kind,name=c.Name,icon=c.Icon,color=c.Color});
 File.WriteAllText(args.Length>1?args[1]:"experiments/electric-meter/overview-profile.json",JsonSerializer.Serialize(new{cards}));Console.WriteLine("PASS: public icon/profile preview exported without broker credentials");return;
}
using var http=new HttpClient(new HttpClientHandler{UseProxy=false}){Timeout=TimeSpan.FromSeconds(10)};
async Task<JsonElement> Info(string path="/info"){using var request=new HttpRequestMessage(HttpMethod.Get,new UriBuilder("http",settings.Host,18790,path).Uri);request.Headers.Authorization=new AuthenticationHeaderValue("Bearer",settings.Key);using var response=await http.SendAsync(request);response.EnsureSuccessStatusCode();using var json=JsonDocument.Parse(await response.Content.ReadAsStringAsync());return json.RootElement.Clone();}
if(args.FirstOrDefault() is "arm-touch" or "read-touch"){
    if(args[0]=="arm-touch"){
        using var arm=new HttpRequestMessage(HttpMethod.Post,new UriBuilder("http",settings.Host,18790,"/touch-trace/arm").Uri);
        arm.Headers.Authorization=new AuthenticationHeaderValue("Bearer",settings.Key);
        using var reply=await http.SendAsync(arm);reply.EnsureSuccessStatusCode();
        Console.WriteLine("Physical swipe capture armed");return;
    }
    var info=await Info();
    int count=info.GetProperty("overviewPerfCount").GetInt32();
    Console.WriteLine($"Armed={info.GetProperty("manualTouchArmed")}, running={info.GetProperty("overviewPerfRunning")}, frames={count}, zoom={info.GetProperty("overviewZoom")}");
    if(count<12 || info.GetProperty("manualTouchArmed").GetBoolean())return;
    var rows=new List<uint[]>();
    for(int offset=0;offset<count;offset+=16){
        var page=await Info("/overview-trace/"+offset);
        rows.AddRange(page.EnumerateArray().Select(row=>row.EnumerateArray().Select(cell=>cell.GetUInt32()).ToArray()));
    }
    var presented=rows.Where(r=>r[7]>1 && r[9]>0).ToArray();
    var moving=presented.Where((r,i)=>i==0 || r[9]!=presented[i-1][9]).ToArray();
    if(moving.Length<2)throw new Exception("Insufficient distinct physical movements");
    var gaps=moving.Skip(1).Zip(moving,(b,a)=>(double)unchecked(b[7]-a[7])).Order().ToArray();
    Console.WriteLine($"{moving.Length}/{presented.Length} distinct displayed finger positions, {1e6/gaps.Average():F1} motion FPS, P95 {gaps[(int)Math.Ceiling(gaps.Length*.95)-1]/1000:F1} ms, max {gaps[^1]/1000:F1} ms");
    if(args.Length>1)File.WriteAllText(args[1],JsonSerializer.Serialize(new{firmware=info.GetProperty("firmware"),rows}));
    return;
}

async Task<JsonElement> Until(Func<JsonElement,bool> test){for(int i=0;i<60;i++){var s=await Info();if(test(s))return s;await Task.Delay(120);}var last=await Info();throw new Exception("Overview did not settle: "+string.Join(", ",new[]{"activeView","overviewZoom","overviewTargetZoom","overviewCacheHits"}.Select(k=>last.GetProperty(k).ToString())));}
if(args.FirstOrDefault()=="clear-trace"){
    using var recovery=new WifiConnection();
    await recovery.OpenAsync(settings.Host,settings.Key);
    recovery.Send(new{type="overview",version=1,action="perfClear"});
    await Task.Delay(350);
    Console.WriteLine("Cleared capture on "+(await Info()).GetProperty("firmware"));return;
}
var initial=await Info();var hash=initial.GetProperty("profileHash").GetString();
if(args.FirstOrDefault()=="status"){foreach(var n in new[]{"firmware","aliceCloud","wifiDisconnects","wifiRssi","batteryMillivolts","batteryPercent","externalPower","activeView","overviewGroups","overviewOpen","overviewZoom","overviewTargetZoom","overviewPanX","overviewPanY","overviewFrames","overviewRenderUs","overviewSpriteBytes","freeHeap","freePsram","displayLastFrameUs","displayLastPublishUs"})if(initial.TryGetProperty(n,out var reading))Console.WriteLine(n+": "+reading);return;}
if(System.Diagnostics.Process.GetProcessesByName("Waveshare.Companion").Length!=0)throw new Exception("Close Companion for the authenticated probe");
using var connection=new WifiConnection();await connection.OpenAsync(settings.Host,settings.Key);
var sender=new WidgetProfileSender();connection.CommandReceived+=(_,command)=>sender.Handle(command);
void Send(string action,int delta=0,int x=180,int y=180)=>connection.Send(new{type="overview",version=1,action,delta,x,y});
if (args.FirstOrDefault() == "profile-capacity")
{
    // Use the Companion's stored pairing and sealed account credential without
    // printing or exporting either. Refuse to overwrite any unsynced profile.
    var broker = configured.Broker;
    if (configured.Profile.Cards.Any(card => card.Alice != null))
    {
        var type = typeof(WidgetProfileStore).Assembly.GetType("Waveshare.Companion.AliceAccount", throwOnError: true)!;
        var account = type.GetMethod("Load", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)!
            .Invoke(null, [settings.DeviceId]);
        broker = broker with { AliceCredential = account == null ? null : (string)type.GetProperty("Credential")!.GetValue(account) };
    }
    var original = configured.Profile.SerializeEnvelope(broker);
    if (WidgetProfile.Hash16(original) != hash) throw new IOException("Local and on-device profile differ. Sync the original profile before running this probe.");
    // Use unbound fixtureCards so the probe never writes to a real device or broker.
    var fixtureGroups = Enumerable.Range(1, 31)
        .Select(i => new WidgetCard($"test-room-{i}", Kind: "group", Name: $"Capacity check room {i:000}", Icon: "i-room"))
        .ToArray();
    var fixtureCards = Enumerable.Range(1, WidgetProfile.MaxCards - fixtureGroups.Length)
        .Select(i => new WidgetCard($"test-card-{i}", Parent: fixtureGroups[(i - 1) % fixtureGroups.Length].Id,
            Kind: "light", Name: $"Capacity check card {i:000}", Icon: "i-bulb"))
        .ToArray();
    var test = new WidgetProfile("Capacity test", fixtureCards[0].Id, [.. fixtureGroups, .. fixtureCards]);
    var bytes = test.SerializeEnvelope(new(""));
    if (bytes.Length <= 12288) throw new IOException("Capacity fixture must exceed the legacy transfer limit.");
    try
    {
        await sender.SendAsync(connection, bytes);
        var stored = await Info("/profile");
        var cardIds = stored.GetProperty("cards").EnumerateArray().Select(item => item.GetProperty("id").GetString());
        if (!cardIds.SequenceEqual(test.Cards.Select(card => card.Id))) throw new IOException("Card list mismatch in device profile.");
        connection.Send(new { type = "wake", version = 1 });
        Send("open");
        var menu = await Until(data => data.GetProperty("overviewOpen").GetBoolean());
        var displayed = menu.GetProperty("overviewItems").EnumerateArray().Select(item => item.GetProperty("id").GetString());
        if (!displayed.ToHashSet().SetEquals(fixtureCards.Select(card => card.Id)) ||
            !menu.GetProperty("overviewGroups").EnumerateArray().Select(item => item.GetProperty("id").GetString()).ToHashSet()
                .SetEquals(fixtureGroups.Select(card => card.Id)))
            throw new IOException("Overview lost one or more cards or groups.");
        Console.WriteLine($"PASS: {test.Cards.Count} cards saved ({bytes.Length} bytes), all {fixtureCards.Length} leaves in {fixtureGroups.Length} groups shown in the overview.");
    }
    finally
    {
        if (!connection.IsOpen) await connection.OpenAsync(settings.Host, settings.Key);
        Send("close");
        await sender.SendAsync(connection, original);
        await Until(data => data.GetProperty("profileHash").GetString() == hash);
        Console.WriteLine("PASS: original profile restored.");
    }
    return;
}
if(args.FirstOrDefault()=="prepare-touch"){
    connection.Send(new{type="wake",version=1});
    Send("open");
    var current=await Until(s=>s.GetProperty("overviewOpen").GetBoolean());
    var z=current.GetProperty("overviewTargetZoom").GetDouble();
    Send("zoom",(int)Math.Round(Math.Log(1.35/z)/.075));
    await Until(s=>Math.Abs(s.GetProperty("overviewZoom").GetDouble()-1.35)<.07);
    Console.WriteLine("Overview ready at medium zoom");return;
}
if (args.FirstOrDefault() is "frame-trace" or "cross-trace" or "scale-sweep")
{
    connection.Send(new { type = "wake", version = 1 });
    Send("open");
    var open = await Until(s => s.GetProperty("overviewOpen").GetBoolean());
    bool sweep = args[0] == "scale-sweep";
    var scales = sweep ? new[] { open.GetProperty("overviewFitZoom").GetDouble(), .35, .55, .75, .90, 1.05, 1.20, 1.35, 1.55, 1.75, 2.0 }
        : args[0] == "cross-trace" && double.TryParse(args.ElementAtOrDefault(3),
            System.Globalization.CultureInfo.InvariantCulture, out double requestedScale)
            ? new[] { Math.Clamp(requestedScale, .12, 2.0) }
            : new[] { args[0] == "cross-trace" ? 1.35 : 2.0 };
    var trials = new List<object>();
    int repetitions = int.TryParse(args.ElementAtOrDefault(2), out int requestedRuns) ? Math.Clamp(requestedRuns, 1, 10) : 3;
    foreach (var scale in scales)
    foreach (int run in Enumerable.Range(1, repetitions))
    {
        foreach (string mode in args[0]!="frame-trace"?new[]{"crossCold","crossWarm"}:new[]{"perfCold","perfWarm"})
        {
            connection.Send(new { type = "wake", version = 1 });
            connection.Send(new { type = "overview", action = mode, version = 1, scale });
            await Until(s => s.GetProperty("overviewPerfRunning").GetBoolean());
            // Avoid any diagnostic HTTP traffic during the recorded animation.
            await Task.Delay(4450);
            var traceInfo = await Until(s => !s.GetProperty("overviewPerfRunning").GetBoolean() && s.GetProperty("overviewPerfCount").GetInt32()>0);
            if(args[0]=="cross-trace" && Math.Abs(traceInfo.GetProperty("overviewZoom").GetDouble()-scale)>.001)
                throw new Exception("Group capture zoom changed during measurement.");
            var count=traceInfo.GetProperty("overviewPerfCount").GetInt32();
            if (sweep && Math.Abs(traceInfo.GetProperty("overviewZoom").GetDouble() - scale) > .001)
                throw new Exception("Scale changed during capture.");
            var rows=new List<uint[]>();
            for(int offset=0;offset<count;offset+=16){
                var page=await Info("/overview-trace/"+offset);
                rows.AddRange(page.EnumerateArray().Select(row=>row.EnumerateArray().Select(cell=>cell.GetUInt32()).ToArray()));
            }
            var trace = rows.ToArray();
            var completed = trace.Where(row => row[7] > 1).ToArray();
            if (trace.Length != count || count >= 192 || completed.Length < 15 || trace.Any(row => row[7] == 1))
                throw new Exception("Trace overflow, insufficient frames, or failed display transfers.");
            var intervals = completed.Zip(completed.Skip(1), (a, b) => unchecked(b[7] - a[7])).ToArray();
            double P95(IEnumerable<uint> samples)
            {
                var sorted = samples.Order().ToArray();
                return sorted[(int)Math.Ceiling(sorted.Length * .95) - 1] / 1000.0;
            }
            double fps = 1_000_000.0 / intervals.Average(n => (double)n);
            Console.WriteLine($"{mode} {run}: {completed.Length}/{trace.Length} frames, {fps:F1} FPS, P95 interval {P95(intervals):F1} ms, render {P95(trace.Select(row => row[1])):F1} ms, cache {P95(trace.Select(row => row[2])):F1} ms / {trace.Sum(row => (long)row[3])} misses, LVGL {P95(completed.Select(row => row[4])):F1} ms, wait {P95(completed.Select(row => row[5])):F1} ms, publish {P95(completed.Select(row => row[6])):F1} ms");
            if(args[0]=="cross-trace"){
                var switches=completed.Zip(completed.Skip(1),(a,b)=>(a,b)).Count(f=>f.a[8]!=f.b[8]);
                if(switches<6)throw new Exception("Route did not repeatedly cross group boundaries");
                Console.WriteLine($"{switches} group changes, longest interval {intervals.Max()/1000.0:F1} ms");
            }
            if (sweep)
                Console.WriteLine($"zoom {scale:F2}, visible {trace.Min(r => r[9])}–{trace.Max(r => r[9])}, P95 after startup {P95(intervals.Skip(4)):F1}ms");
            trials.Add(new { mode, run, scale, trace });
        }
    }
    var output = args.ElementAtOrDefault(1) ?? "artifacts/overview-frame-traces.json";
    File.WriteAllText(output, JsonSerializer.Serialize(new {
        firmware = initial.GetProperty("firmware"),
        columns = new[] { "renderStart", "renderUs", "cacheUs", "misses", "composeUs", "waitUs", "publishUs", "completeUs","group","visibleCards" },
        trials
    }));
    Send("perfClear");
    Send("reset");
    return;
}
if (args.FirstOrDefault() == "performance")
{
    connection.Send(new { type = "wake", version = 1 });
    Send("open");
    Send("reset");
    await Until(s => s.GetProperty("overviewOpen").GetBoolean());
    Send("zoom", 40);
    await Until(s =>
    {
        if (s.GetProperty("overviewTargetZoom").GetDouble() < 2) Send("zoom", 40);
        return s.GetProperty("overviewZoom").GetDouble() > 1.995;
    });
    var render = new List<double>();
    var rates = new List<double>();
    for (int run = 0; run < 3; run++)
    {
        Send("press");
        await Task.Delay(150);
        var sampleStart = await Info();
        var timer = Stopwatch.StartNew();
        try
        {
            for (int i = 0; i < 105; i++)
            {
                await Task.Delay(TimeSpan.FromMilliseconds(Math.Max(0, i * 20 - timer.Elapsed.TotalMilliseconds)));
                double angle = i * Math.PI * 2 / 52;
                Send("move", x: 180 + (int)(75 * Math.Sin(angle)), y: 180 + (int)(45 * (1 - Math.Cos(angle))));
            }
            var after = await Info();
            double seconds = timer.Elapsed.TotalSeconds;
            double rate(string key) => (after.GetProperty(key).GetDouble() - sampleStart.GetProperty(key).GetDouble()) / seconds;
            rates.Add(rate("displayFrameCount"));
            render.Add(after.GetProperty("overviewRenderUs").GetDouble() / 1000);
            double cacheMisses = after.GetProperty("overviewCacheMisses").GetDouble() - sampleStart.GetProperty("overviewCacheMisses").GetDouble();
            Console.WriteLine($"{after.GetProperty("firmware")} run {run + 1}: {rates[^1]:F1} displayed FPS, {rate("overviewFrames"):F1} rendered FPS, last render {render[^1]:F1} ms, panel {after.GetProperty("displayLastPublishUs").GetDouble() / 1000:F1} ms, cache misses {cacheMisses}, errors {after.GetProperty("displayFlushErrors")}");
            if (after.GetProperty("displayFlushErrors").GetInt32() != sampleStart.GetProperty("displayFlushErrors").GetInt32())
                throw new Exception("Display transfer errors increased.");
        }
        finally { Send("release"); }
        await Task.Delay(250);
    }
    Send("reset");
    Console.WriteLine($"Median on-screen FPS {rates.Order().ElementAt(1):F1}, median last render {render.Order().ElementAt(1):F1} ms");
    return;
}
async Task Tap(JsonElement item){
 int x=(int)Math.Round(item.GetProperty("x").GetDouble()),y=(int)Math.Round(item.GetProperty("y").GetDouble());
 Send("press",x:x,y:y);await Task.Delay(120);Send("release",x:x,y:y);
}
// Check direct TLS on the board with an intentionally unauthorised test credential.
if(args.FirstOrDefault()=="alice-cloud"){
 var original=configured.Profile.SerializeEnvelope(configured.Broker);
 if(hash!=WidgetProfile.Hash16(original))throw new IOException("Device/local profiles differ.");
 if(configured.Profile.Cards.Any(c=>c.Alice!=null))throw new IOException("Use a profile without existing Alice credentials for this test.");
 var card=new WidgetCard("cloud-test",Kind:"light",Name:"Cloud test",Alice:new AliceBinding("mediaknob-test",Toggle:true));
 var mixed=configured.Profile with {Start=card.Id,Cards=configured.Profile.Cards.Append(card).ToArray()};
 var token="mediaknob-invalid-test"u8.ToArray();
 var envelope=new byte[token.Length+28];RandomNumberGenerator.Fill(envelope.AsSpan(0,12));
 var key=Convert.FromHexString(settings.Key);
 using(var aes=new AesGcm(key,16)) aes.Encrypt(envelope.AsSpan(0,12),token,envelope.AsSpan(28),envelope.AsSpan(12,16));
 CryptographicOperations.ZeroMemory(key);
 try{
   foreach(bool useBroker in new[]{false,true}){
     var broker=(useBroker ? configured.Broker : new BrokerConfiguration("")) with {AliceCredential=Convert.ToHexStringLower(envelope)};
     await sender.SendAsync(connection,mixed.SerializeEnvelope(broker));
     connection.Dispose();
     var timer=Stopwatch.StartNew();
     while(true){
       var info=await Info();var cloud=info.GetProperty("aliceCloud");
       var code=cloud.GetProperty("lastHttpStatus").GetInt32();
       if((code==401||code==403) && info.GetProperty("brokerConnected").GetBoolean()==(useBroker && broker.Host.Length>0))break;
       if(timer.Elapsed.TotalSeconds>85)throw new IOException("Autonomous TLS probe: "+cloud.ToString());
       await Task.Delay(1000);
     }
     await connection.OpenAsync(settings.Host,settings.Key);
     Console.WriteLine("PASS: device reached Yandex with Companion disconnected; MQTT "+(useBroker ? "enabled" : "disabled"));
   }
   var safe=await Info("/profile");
   if(safe.GetProperty("broker").TryGetProperty("aliceCredential",out _))throw new IOException("Credential in public profile");
 }finally{
   if(!connection.IsOpen)await connection.OpenAsync(settings.Host,settings.Key);
   await sender.SendAsync(connection,original);
   await Until(s=>s.GetProperty("profileHash").GetString()==hash);
   Console.WriteLine("Original profile restored.");
 }
 return;
}
if(args.FirstOrDefault()=="state-art"){
 var original=configured.Profile.SerializeEnvelope(configured.Broker);
 if(WidgetProfile.Hash16(original)!=hash)throw new Exception("Local and device profiles differ");
 var light=configured.Profile.Cards.First(c=>c.Kind=="light"&&(c.Mqtt?.RangeState is {Length:>0}||c.Device.Length>0));
 var stateTopic=light.Mqtt?.RangeState??$"/devices/{light.Device}/controls/{light.Control}";
 var cards=new[]{new WidgetCard("test-on",Kind:"light",Name:"Test on",Min:-1000,Max:1000,
   Mqtt:new WidgetMqttBinding(RangeState:stateTopic),ArtData:"EEEmmm",OffArtData:"EEmm"),
   new WidgetCard("test-off",Kind:"light",Name:"Test off",Min:1000,Max:2000,
   Mqtt:new WidgetMqttBinding(RangeState:stateTopic, RangeCommand:"test/arc/set",ControlType:"range"),ArtData:"EEEmmm",OffArtData:"EEmm"),
   new WidgetCard("test-switch",Kind:"light",Name:"Switch",Mqtt:new WidgetMqttBinding(RangeState:stateTopic,RangeCommand:"test/arc/set",
     TapMode:"toggle",TapState:stateTopic,OnTopic:"test/switch/set",ControlType:"switch"))};
 var demo=new WidgetProfile("Test","test-on",cards);
 try{
  await sender.SendAsync(connection,demo.SerializeEnvelope(configured.Broker));
  connection.Send(new{type="wake",version=1});
  await Until(s=>s.GetProperty("displayedGlyph").GetString()=="custom-on"&&s.GetProperty("lightVisualState").GetString()=="on");
  Send("open");Send("reset");
  var menu=await Until(s=>s.TryGetProperty("overviewItems",out var items)&&items.EnumerateArray().Any(n=>n.GetProperty("glyph").GetString()=="custom-off"));
  await Task.Delay(250);
  menu=await Info();
  await Tap(menu.GetProperty("overviewItems").EnumerateArray().Single(n=>n.GetProperty("id").GetString()=="test-off"));
  var result=await Until(s=>!s.GetProperty("overviewOpen").GetBoolean()&&s.GetProperty("displayedGlyph").GetString()=="custom-off");
  Console.WriteLine($"PASS: independent imported on/off icons in overview and leaf; opening animation rendered {result.GetProperty("openingFrames")} frames, peak CPU draw {result.GetProperty("openingPeakUs")} us");
  if(result.GetProperty("openingArcFrames").GetInt32()<2 || !result.GetProperty("deviceArcVisible").GetBoolean())throw new Exception("Dimmer arc missing during opening");
  Send("open");Send("reset");await Task.Delay(350);
  menu=await Info();
  await Tap(menu.GetProperty("overviewItems").EnumerateArray().Single(n=>n.GetProperty("id").GetString()=="test-switch"));
  var binary=await Until(s=>!s.GetProperty("overviewOpen").GetBoolean()&&s.GetProperty("currentCard").GetString()=="test-switch");
  if(binary.GetProperty("deviceArcVisible").GetBoolean() || binary.GetProperty("openingArcFrames").GetInt32()!=0)throw new Exception("Switch has a range arc");
  Console.WriteLine($"PASS: dimmer arc present in {result.GetProperty("openingArcFrames")} animation frames; switch arc absent during and after entry");
 }finally{
  Send("close");
  await sender.SendAsync(connection,original);
  await Until(s=>s.GetProperty("profileHash").GetString()==hash);
 }
 return;
}
var leaves=configured.Profile.Cards.Where(c=>c.Kind!="group").ToArray();
connection.Send(new{type="wake",version=1});Send("open");Send("reset");
var grid=await Until(s=>s.GetProperty("overviewOpen").GetBoolean()&&s.GetProperty("overviewVisible").GetInt32()==leaves.Length);
if(grid.GetProperty("meterExperimentEnabled").GetBoolean()||!grid.GetProperty("overviewScaleCacheReady").GetBoolean())throw new Exception("Unexpected active meters or unavailable sprite cache");
await Task.Delay(300); grid=await Info();
var items=grid.GetProperty("overviewItems").EnumerateArray().ToArray();
if(!items.Select(n=>n.GetProperty("id").GetString()).Order().SequenceEqual(leaves.Select(c=>c.Id).Order()))throw new Exception("Overview membership mismatch");
var groups=grid.GetProperty("overviewGroups").EnumerateArray().ToArray();
var heading=groups.Single(g=>g.GetProperty("visible").GetBoolean());
Console.WriteLine($"PASS: {items.Length} direct entries, {groups.Length} groups, one contextual heading, no meter demo");
var device=leaves.First(c=>c.Parent.Length>0&&c.Kind=="light");
await Tap(heading);
var focused=await Until(s=>s.GetProperty("overviewZoom").GetDouble()>1&&Math.Abs(s.GetProperty("overviewZoom").GetDouble()-s.GetProperty("overviewTargetZoom").GetDouble())<.002);
await Task.Delay(500);
var before=await Info();var oldHits=before.GetProperty("overviewCacheHits").GetInt32();
Send("repaint");
var warm=await Until(s=>s.GetProperty("overviewCacheHits").GetInt32()>oldHits);
Console.WriteLine($"PASS: heading focuses group and warm draw reuses scaled sprites, render {warm.GetProperty("overviewRenderUs")} us");
Send("zoom",40);
var near=await Until(s=>{
 if(s.GetProperty("overviewZoom").GetDouble()<=1.95||s.GetProperty("overviewFocusedDevice").GetString()?.Length==0)return false;
 var group=s.GetProperty("overviewFocusedGroup").GetInt32();
 var dots=s.GetProperty("overviewItems").EnumerateArray().ToArray();
 return dots.Any(n=>n.GetProperty("group").GetInt32()==group)
   && dots.All(n=>n.GetProperty("group").GetInt32()==group?n.GetProperty("size").GetDouble()>111:n.GetProperty("size").GetDouble()<76);
});
var focusedId=near.GetProperty("overviewFocusedDevice").GetString();
if(near.GetProperty("overviewGroups").EnumerateArray().Any(g=>g.GetProperty("visible").GetBoolean())||
   !near.GetProperty("overviewItems").EnumerateArray().Any(item=>item.GetProperty("id").GetString()==focusedId))
 throw new Exception("High zoom must focus one device and replace the group heading");
Send("zoom",-40);
var far=await Until(s=>s.GetProperty("overviewZoom").GetDouble()<.3&&s.GetProperty("overviewFocusedDevice").GetString()=="");
if(far.GetProperty("overviewGroups").EnumerateArray().Count(g=>g.GetProperty("visible").GetBoolean())!=1)
 throw new Exception("Group heading did not return");
Console.WriteLine("PASS: high zoom focuses a single device, zoom out restores group heading");
Console.WriteLine("PASS: all icons in the focused group enlarge together, adjacent groups stay smaller");
foreach(var axis in new[]{"overviewPanX","overviewPanY"})
 if(Math.Abs(far.GetProperty(axis).GetDouble()-warm.GetProperty(axis).GetDouble())>2)throw new Exception("Zoom displaced the centered group");
Console.WriteLine("PASS: zoom out preserves the centered group");
Send("reset");
await Task.Delay(300);
var position=await Info();
await Tap(position.GetProperty("overviewItems").EnumerateArray().Single(n=>n.GetProperty("id").GetString()==device.Id));
var opened=await Until(s=>!s.GetProperty("overviewOpen").GetBoolean()&&s.GetProperty("currentCard").GetString()==device.Id);
if(!opened.GetProperty("brokerConnected").GetBoolean()||opened.GetProperty("profileHash").GetString()!=hash||opened.GetProperty("displayFlushErrors").GetInt32()!=0)throw new Exception("MQTT, profile or display check failed");
Send("open");
var returned=await Until(s=>s.GetProperty("overviewOpen").GetBoolean()&&Math.Abs(s.GetProperty("overviewZoom").GetDouble()-position.GetProperty("overviewZoom").GetDouble())<.003);
if(Math.Abs(returned.GetProperty("overviewPanX").GetDouble()-position.GetProperty("overviewPanX").GetDouble())>2||Math.Abs(returned.GetProperty("overviewPanY").GetDouble()-position.GetProperty("overviewPanY").GetDouble())>2)throw new Exception("Camera position changed");
Send("zoom",40);
var close=await Until(s=>s.GetProperty("overviewZoom").GetDouble()>1.95&&s.GetProperty("overviewFocusedDevice").GetString()?.Length>0);
var marked=close.GetProperty("overviewItems").EnumerateArray().Single(n=>n.GetProperty("id").GetString()==close.GetProperty("overviewFocusedDevice").GetString());
int dragX=(int)Math.Round(marked.GetProperty("x").GetDouble()),dragY=(int)Math.Round(marked.GetProperty("y").GetDouble());
int movedX=dragX+(dragX<=180?24:-24);
Send("press",x:dragX,y:dragY);
await Task.Delay(100);
Send("move",x:movedX,y:dragY);
try{
 var moving=await Until(s=>Math.Abs(s.GetProperty("overviewPanX").GetDouble()-close.GetProperty("overviewPanX").GetDouble())>4&&s.GetProperty("overviewFocusedDevice").GetString()?.Length>0);
 Console.WriteLine($"PASS: focus remains visible while dragging a large icon, render {moving.GetProperty("overviewRenderUs")} us");
}finally{Send("release",x:movedX,y:dragY);}
Send("reset");
Console.WriteLine("PASS: direct light entry, remembered overview, MQTT connected, original profile and zero display errors");
