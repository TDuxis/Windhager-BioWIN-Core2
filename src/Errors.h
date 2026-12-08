#pragma once
#include <stdint.h>
// Original BioWIN operating manual, 2009, pp. 46-50.
struct ErrorInfo {uint16_t code; const char* type; const char* text;};
constexpr ErrorInfo errors[]={
{5,"AL","Askutmatning fel"},{6,"AL","Matarskruvens motor fel"},{16,"AL","Rökgasfläkt fel"},{37,"AL","Pelletslucka öppnas ej"},{62,"AL","Luft-/avgasspjäll fel"},{71,"AL","Säkerhetsbrytare öppen"},{76,"AL","Panntemperaturgivare fel"},{78,"AL","Thermocontrol-givare fel"},{114,"AL","Buffertgivare fel"},{128,"AL","Flamman slocknat i drift"},{133,"AL","Överhettningsskydd utlöst"},{135,"AL","Matarskruvens rör för varmt"},{171,"AL","Tändning misslyckades"},{187,"AL","Ingen kontakt med styrkort"},{188,"AL","Internt kommunikationsfel"},{195,"AL","Eldstadslucka öppen i drift"},
{238,"FE","Ingen pellets sugs fram"},{239,"FE","Sugsondsomkopplare fel"},{281,"FE","Rökgastemperaturgivare fel"},{381,"FE","Pelletsmatning tidsspärrad"},{382,"FE","Pelletslucka stängs ej"},{390,"FE","Rengöring krävs"},
{438,"IN","En pelletszon tom"},{581,"IN","Pellets snart slut"},{582,"IN","Pellets slut"},{590,"IN","Rengöring snart"},{595,"IN","Eldstadslucka öppen"}};
inline const ErrorInfo* errorInfo(uint16_t c){for(auto &e:errors)if(e.code==c)return &e;return nullptr;}
