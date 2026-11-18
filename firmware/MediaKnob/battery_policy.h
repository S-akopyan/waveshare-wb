#pragma once

// Approximate single-cell Li-ion discharge curve under load, millivolts.
inline int batteryEstimate(int mv)
{
  const int voltage[]={3200,3300,3470,3570,3630,3670,3730,3800,3880,3980,4100,4200};
  const int percent[]={0,1,5,10,15,20,35,50,65,80,95,100};
  if(mv<=voltage[0])return 0;
  for(unsigned i=1;i<sizeof(voltage)/sizeof(voltage[0]);i++){
    if(mv<=voltage[i])return percent[i-1]+((mv-voltage[i-1])*(percent[i]-percent[i-1])+(voltage[i]-voltage[i-1])/2)/(voltage[i]-voltage[i-1]);
  }
  return 100;
}
inline int batteryWarningBand(int percent)
{
  return percent<=1 ? 4 : percent<=5 ? 3 : percent<=10 ? 2 : percent<=15 ? 1 : 0;
}
