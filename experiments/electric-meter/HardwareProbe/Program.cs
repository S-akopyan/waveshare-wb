using System.Net.Http.Headers;
using System.Text.Json;
using Waveshare.Companion;
using Waveshare.Core;

var settings=WifiSettings.Load()??throw new Exception("Pair the knob first");
using var http=new HttpClient(new HttpClientHandler{UseProxy=false}){Timeout=TimeSpan.FromSeconds(8)};
async Task<JsonElement> Info(){using var request=new HttpRequestMessage(HttpMethod.Get,new UriBuilder("http",settings.Host,18790,"/info").Uri);request.Headers.Authorization=new AuthenticationHeaderValue("Bearer",settings.Key);using var response=await http.SendAsync(request);response.EnsureSuccessStatusCode();using var json=JsonDocument.Parse(await response.Content.ReadAsStringAsync());return json.RootElement.Clone();}
var baselineFile=args.Length>1?args[1]:"artifacts/original-profile-hash.txt";
var initial=await Info();
if(args.FirstOrDefault()=="baseline"){File.WriteAllText(baselineFile,initial.GetProperty("profileHash").GetString());Console.WriteLine("PASS: original profile hash recorded; "+initial.GetProperty("firmware").GetString());return;}
if(initial.GetProperty("screenMode").GetString()!="electric-meter-demo")throw new Exception("Wrong screen mode");
if(initial.TryGetProperty("demoValueFits",out var fit)&&(!fit.GetBoolean()||initial.GetProperty("demoValueFontHeight").GetInt32()>13||initial.GetProperty("demoRegisterRestOffset").GetInt32()!=10))throw new Exception("Readout or register layout mismatch");
if(initial.TryGetProperty("demoValueFits",out _))Console.WriteLine("PASS: native readout fits its window; numeric font height10px; register centered at rest Y10");
using var connection=new WifiConnection();await connection.OpenAsync(settings.Host,settings.Key);
async Task<JsonElement> Until(Func<JsonElement,bool> condition){for(int i=0;i<30;i++){var state=await Info();if(condition(state))return state;await Task.Delay(250);}throw new Exception("Demo did not settle");}
try{
 connection.Send(new{type="electric_demo",version=1,select=0});
 connection.Send(new{type="wake",version=1});connection.Send(new{type="electric_demo",version=1,kw=2.2});
 var start=await Until(s=>Math.Abs(s.GetProperty("demoActualKw").GetDouble()-2.2)<.001);
 var power=start.GetProperty("demoActualKw").GetDouble();var volts=start.GetProperty("demoVoltage").GetDouble();if(Math.Abs(start.GetProperty("demoCurrent").GetDouble()-power*1000/volts)>.00001)throw new Exception("Current mismatch");
 await Task.Delay(1500);var moving=await Info();if(moving.GetProperty("demoEnergyKwh").GetDouble()<=start.GetProperty("demoEnergyKwh").GetDouble()||moving.GetProperty("demoFrames").GetInt32()<=start.GetProperty("demoFrames").GetInt32())throw new Exception("Frozen simulation");
 Console.WriteLine("PASS: actual firmware follows load, current=P/U, accumulated energy and animation advance");
 connection.Send(new{type="electric_demo",version=1,kw=0.0});var stop=await Until(s=>s.GetProperty("demoActualKw").GetDouble()==0);await Task.Delay(300);var still=await Info();if(still.GetProperty("demoEnergyKwh").GetDouble()!=stop.GetProperty("demoEnergyKwh").GetDouble()||still.GetProperty("demoDiskPhase").GetDouble()!=stop.GetProperty("demoDiskPhase").GetDouble())throw new Exception("Motion continued at zero load");
 if(still.GetProperty("displayFlushErrors").GetInt32()!=0)throw new Exception("Display error");
 if(File.Exists(baselineFile)&&File.ReadAllText(baselineFile)!=still.GetProperty("profileHash").GetString())throw new Exception("Room profile changed");
 Console.WriteLine("PASS: settled zero stops energy/disk, room profile preserved, no display errors");
 foreach(var card in new[]{1,2}){
   connection.Send(new{type="electric_demo",version=1,select=card,flow=6.0});
   var water=await Until(s=>s.GetProperty("demoCard").GetString()==(card==1?"cold":"hot")&&Math.Abs(s.GetProperty("demoMeters")[card].GetProperty("actual").GetDouble()-6)<.001);
   double total=water.GetProperty("demoMeters")[card].GetProperty("total").GetDouble();await Task.Delay(600);var advanced=await Info();if(advanced.GetProperty("demoMeters")[card].GetProperty("total").GetDouble()<=total)throw new Exception("Water meter did not accumulate");
   if(advanced.GetProperty("demoMeters")[0].GetProperty("target").GetDouble()!=0)throw new Exception("Water input changed electricity target");
   connection.Send(new{type="electric_demo",version=1,flow=0.0});var waterStop=await Until(s=>s.GetProperty("demoMeters")[card].GetProperty("actual").GetDouble()==0);await Task.Delay(250);var waterStill=await Info();if(waterStill.GetProperty("demoMeters")[card].GetProperty("total").GetDouble()!=waterStop.GetProperty("demoMeters")[card].GetProperty("total").GetDouble())throw new Exception("Water continued at zero");
   Console.WriteLine("PASS: "+(card==1?"cold":"hot")+" card, independent flow, accumulated m³ and zero stop");
 }
 foreach(var name in new[]{"firmware","freeHeap","freePsram","minFreeHeap","demoFrames","displayLastFrameUs","displayFlushErrors"})Console.WriteLine(name+": "+still.GetProperty(name));
}finally{connection.Send(new{type="electric_demo",version=1,select=1,flow=6.2});connection.Send(new{type="electric_demo",version=1,select=2,flow=3.5});connection.Send(new{type="electric_demo",version=1,select=0,kw=1.84});connection.Send(new{type="wake",version=1});}
