// Модульные тесты модуля variant_mine.hpp (без запуска сервера).
// Сборка (Windows, Developer Command Prompt for VS, из корня проекта):
//   cl /EHsc /utf-8 /Fe:tests\test_variant_mine.exe tests\test_variant_mine.cpp
// Сборка (Linux / MSYS2):
//   g++ -std=c++17 tests/test_variant_mine.cpp -o tests/test_variant_mine
// Запуск: tests\test_variant_mine.exe ; код возврата 0 - все проверки пройдены.
#include "../src/modules/individual/variant_mine.hpp"
#include <iostream>
using namespace std;
static string run(const string& body){
    auto in=TaskVariant::parse(body);
    string e=TaskVariant::validate(in);
    if(!e.empty()) return "ERR:"+e;
    return TaskVariant::to_json(TaskVariant::calculate(in));
}
static string P(const string& name,int d,int m,const string& pr,const string& l,const string& ma,const string& mt){
    return "{\"name\":\""+name+"\",\"demand\":"+to_string(d)+",\"minimum\":"+to_string(m)+",\"profit\":"+pr+",\"labor\":"+l+",\"machine\":"+ma+",\"material\":"+mt+"}";
}
static string B(int st,const string& cap,const string& prods){
    return "{\"strategy\":"+to_string(st)+",\"capacity\":"+cap+",\"products\":["+prods+"]}";
}
static const string CAP="{\"labor\":100,\"machine\":100,\"material\":200}";
static int fails=0,total=0;
static void expect_has(const string& id,const string& body,const string& needle){
    total++; string r=run(body);
    bool ok=r.find(needle)!=string::npos;
    if(!ok){fails++;cout<<"FAIL "<<id<<" want '"<<needle<<"' got "<<r.substr(0,300)<<"\n";}
    else cout<<"PASS "<<id<<"\n";
}
int main(){
    string bolt=P("Болт М8",1000,0,"4.5","0.01","0.02","0.05");
    expect_has("T01 test1 s3",B(3,CAP,bolt),"\"total_profit\":4500.00");
    expect_has("T02 test1 s1",B(1,CAP,bolt),"\"total_units\":1000");
    expect_has("T03 test1 s2",B(2,CAP,bolt),"\"demand_met\":true");
    expect_has("T04 test1 s4",B(4,CAP,bolt),"\"best_strategy\":1");
    expect_has("T05 test2 infeasible",B(3,"{\"labor\":300,\"machine\":500,\"material\":500}",P("Корпус",100,80,"300","5","2","1")),"ERR:mandatory minimum is not feasible: not enough resource 'labor'");
    expect_has("T06 empty body","","ERR:invalid JSON");
    expect_has("T07 not json","hello","ERR:invalid JSON");
    expect_has("T08 array root","[1,2]","ERR:request body must be a JSON object");
    expect_has("T09 no strategy","{\"capacity\":"+CAP+",\"products\":["+bolt+"]}","ERR:strategy is required");
    expect_has("T10 strategy 0",B(0,CAP,bolt),"ERR:strategy must be an integer in [1, 4]");
    expect_has("T11 strategy 5",B(5,CAP,bolt),"ERR:strategy must be an integer in [1, 4]");
    expect_has("T12 strategy 1.5","{\"strategy\":1.5,\"capacity\":"+CAP+",\"products\":["+bolt+"]}","ERR:strategy must be an integer");
    expect_has("T13 strategy string","{\"strategy\":\"1\",\"capacity\":"+CAP+",\"products\":["+bolt+"]}","ERR:strategy must be a number");
    expect_has("T14 no capacity","{\"strategy\":1,\"products\":["+bolt+"]}","ERR:capacity is required");
    expect_has("T15 capacity negative",B(1,"{\"labor\":-1,\"machine\":100,\"material\":200}",bolt),"ERR:capacity.labor must be in [0, 1000000000]");
    expect_has("T16 capacity too big",B(1,"{\"labor\":1e10,\"machine\":100,\"material\":200}",bolt),"ERR:capacity.labor must be in");
    expect_has("T17 capacity missing key",B(1,"{\"labor\":1,\"machine\":100}",bolt),"ERR:capacity.material is required");
    expect_has("T18 no products","{\"strategy\":1,\"capacity\":"+CAP+"}","ERR:products is required");
    expect_has("T19 empty products",B(1,CAP,""),"ERR:products must contain from 1 to 20 items");
    { string many; for(int i=0;i<21;i++){ if(i) many+=","; many+=P("p"+to_string(i),10,0,"1","0","0","0"); }
      expect_has("T20 21 products",B(1,CAP,many),"ERR:products must contain from 1 to 20 items"); }
    { string many; for(int i=0;i<20;i++){ if(i) many+=","; many+=P("p"+to_string(i),10,0,"1","0","0","0"); }
      expect_has("T21 20 products ok",B(1,CAP,many),"\"total_units\":200"); }
    expect_has("T22 empty name",B(1,CAP,P("",10,0,"1","0","0","0")),"ERR:products[1].name must be 1..40 bytes long");
    expect_has("T23 blank name",B(1,CAP,P("   ",10,0,"1","0","0","0")),"ERR:products[1].name must not be blank");
    expect_has("T24 long name",B(1,CAP,P(string(41,'a'),10,0,"1","0","0","0")),"ERR:products[1].name must be 1..40 bytes long");
    expect_has("T25 name 40 ok",B(1,CAP,P(string(40,'a'),10,0,"1","0","0","0")),"\"total_units\":10");
    expect_has("T26 control char",B(1,CAP,P("a\\tb",10,0,"1","0","0","0")),"ERR:products[1].name must not contain control characters");
    expect_has("T27 duplicate",B(1,CAP,P("a",10,0,"1","0","0","0")+","+P("a",10,0,"1","0","0","0")),"ERR:products[2].name must be unique");
    expect_has("T28 demand 0",B(1,CAP,P("a",0,0,"1","0","0","0")),"ERR:products[1].demand must be an integer in [1, 1000000]");
    expect_has("T29 demand big",B(1,CAP,P("a",1000001,0,"1","0","0","0")),"ERR:products[1].demand must be an integer in [1, 1000000]");
    expect_has("T30 demand 1e6 ok",B(1,CAP,P("a",1000000,0,"1","0","0","0")),"\"total_units\":1000000");
    expect_has("T31 demand frac","{\"strategy\":1,\"capacity\":"+CAP+",\"products\":[{\"name\":\"a\",\"demand\":1.5,\"minimum\":0,\"profit\":1,\"labor\":0,\"machine\":0,\"material\":0}]}","ERR:products[1].demand must be an integer");
    expect_has("T32 minimum > demand",B(1,CAP,P("a",10,11,"1","0","0","0")),"ERR:products[1].minimum must be an integer in [0, demand]");
    expect_has("T33 minimum negative",B(1,CAP,P("a",10,-1,"1","0","0","0")),"ERR:products[1].minimum must be an integer in [0, demand]");
    expect_has("T34 profit big",B(1,CAP,P("a",10,0,"1000001","0","0","0")),"ERR:products[1].profit must be in");
    expect_has("T35 need negative",B(1,CAP,P("a",10,0,"1","-1","0","0")),"ERR:products[1].labor must be in [0, 1000000]");
    expect_has("T36 need big",B(1,CAP,P("a",10,0,"1","0","0","1000001")),"ERR:products[1].material must be in [0, 1000000]");
    expect_has("T37 trailing garbage",B(1,CAP,bolt)+" x","ERR:invalid JSON: unexpected data");
    expect_has("T38 number overflow",B(1,CAP,P("a",10,0,"1e999","0","0","0")),"ERR:invalid JSON: number is out of range");
    expect_has("T39 NaN literal",B(1,CAP,P("a",10,0,"NaN","0","0","0")),"ERR:invalid JSON");
    expect_has("T40 deep nesting",string(100,'[')+string(100,']'),"ERR:invalid JSON: JSON is nested too deeply");
    expect_has("T41 bad utf8",B(1,CAP,P("\xff\xfe",10,0,"1","0","0","0")),"ERR:products[1].name must be valid UTF-8");
    expect_has("T42 negative profit not planned",B(1,CAP,P("loss",10,0,"-5","1","1","1")),"\"total_units\":0");
    expect_has("T43 negative profit min kept",B(1,CAP,P("loss",10,3,"-5","1","1","1")),"\"total_units\":3");
    expect_has("T44 zero capacity zero need",B(1,"{\"labor\":0,\"machine\":0,\"material\":0}",P("free",10,0,"2","0","0","0")),"\"total_units\":10");
    expect_has("T45 zero capacity limits",B(1,"{\"labor\":0,\"machine\":0,\"material\":0}",P("a",10,0,"2","1","0","0")),"\"limiting_resources\":[\"labor\"]");
    expect_has("T46 json escapes in name",B(1,CAP,P("a\\\"b\\\\c",1,0,"1","0","0","0")),"\"name\":\"a\\\"b\\\\c\"");
    expect_has("T47 unicode escape","{\"strategy\":1,\"capacity\":"+CAP+",\"products\":[{\"name\":\"\\u0411\\u043e\\u043b\\u0442\",\"demand\":1,\"minimum\":0,\"profit\":1,\"labor\":0,\"machine\":0,\"material\":0}]}","\"name\":\"Болт\"");
    expect_has("T48 compare picks max",B(4,"{\"labor\":10,\"machine\":1000,\"material\":1000}",P("A",100,0,"10","1","0","0")+","+P("B",100,0,"9","0.1","0","0")),"\"comparison\"");
    cout<<"\n"<<(total-fails)<<"/"<<total<<" passed\n";
    return fails?1:0;
}
