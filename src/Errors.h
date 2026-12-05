#pragma once
#include <stdint.h>
// Original BioWIN operating manual, 2009, pp. 46-50. ASCII for default font.
struct ErrorInfo {uint16_t code; const char* type; const char* text;};
constexpr ErrorInfo errors[]={
{5,"AL","Askutmatning fel"},{6,"AL","Matarskruvens motor fel"},{16,"AL","Rokgasflakt fel"},{37,"AL","Pelletslucka oppnas ej"},{62,"AL","Luft-/avgasspjall fel"},{71,"AL","Sakerhetsbrytare oppen"},{76,"AL","Panntemperaturgivare fel"},{78,"AL","Thermocontrol-givare fel"},{114,"AL","Buffertgivare fel"},{128,"AL","Flamman slocknat i drift"},{133,"AL","Overhettningsskydd utlost"},{135,"AL","Matarskruvens ror for varmt"},{171,"AL","Tandning misslyckades"},{187,"AL","Ingen kontakt med styrkort"},{188,"AL","Internt kommunikationsfel"},{195,"AL","Eldstadslucka oppen i drift"},
{238,"FE","Ingen pellets sugs fram"},{239,"FE","Sugsondsomkopplare fel"},{281,"FE","Rokgastemperaturgivare fel"},{381,"FE","Pelletsmatning tidssparrad"},{382,"FE","Pelletslucka stangs ej"},{390,"FE","Rengoring kravs"},
{438,"IN","En pelletszon tom"},{581,"IN","Pellets snart slut"},{582,"IN","Pellets slut"},{590,"IN","Rengoring snart"},{595,"IN","Eldstadslucka oppen"}};
inline const ErrorInfo* errorInfo(uint16_t c){for(auto &e:errors)if(e.code==c)return &e;return nullptr;}
