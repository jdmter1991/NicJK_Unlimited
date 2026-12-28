/* GPL-2.0. Validate a local checkpoint without loading a simulation or executing its program. */
#pragma once
#include "store.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
using Bytes=std::vector<unsigned char>;
constexpr std::uint32_t limit=50u<<20;
struct Header {
    std::uint32_t magic,version,bytes,digest;
    q1_party_t party;
};
std::string status;
void require(bool ok,const char *why) { if(!ok) throw std::runtime_error(why); }
bool slug(const char *s,size_t size) {
    if(!s || !*s) return false;
    for(size_t i=0;i<size;i++) {
        char c=s[i];
        if(!c) return true;
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_')) return false;
    }
    return false;
}
fs::path location(const char *home,const char *slot,int mode) {
    require(home && *home && slug(slot,33) && (mode==Q1_SOLO||mode==Q1_COOP),"invalid save name or mode");
    auto dir=fs::path(home)/"nicjk"/"q1saves"/(mode==Q1_SOLO?"solo":"coop");
    return dir/(std::string("save_")+slot+".qsv");
}
std::uint32_t hash(const Header &h,const Bytes &data) {
    std::uint32_t v=2166136261u;
    auto p=reinterpret_cast<const unsigned char *>(&h.party);
    for(size_t i=0;i<sizeof(h.party);i++) v=(v^p[i])*16777619u;
    for(auto byte:data) v=(v^byte)*16777619u;
    return v;
}
void validate(const Header &h,int mode) {
    auto &p=h.party;
    auto &g=p.game;
    require(h.magic==0x31534a4e && (h.version==1 || (h.version==2 && g.rules!=Q1_CLASSIC)) &&
            h.bytes<=limit,"incompatible checkpoint");
    auto extra=h.version==2?sizeof(q1_equipment_t):0;
    require(g.mode==mode && unsigned(g.skill)<4 && g.capacity>=1 && g.capacity<=Q1_SEATS &&
            unsigned(g.rules)<=Q1_HYBRID && slug(p.alias,sizeof p.alias) && slug(g.profile,sizeof g.profile) &&
            slug(g.map,sizeof g.map) && slug(g.manifest,sizeof g.manifest) && slug(p.campaign,sizeof p.campaign) &&
            p.nextMember>=0 && p.nextMember<1000000000 && (p.transition==0 || p.transition==1) &&
            !p.practice && h.bytes>=extra && (p.transition==(h.bytes==extra)),"invalid party metadata");
    for(int i=0;i<Q1_SEATS;i++) {
        auto &m=p.members[i];
        require(m.id>=0 && m.id<=p.nextMember && (!m.id || i<g.capacity) && !m.label[31] &&
                unsigned(m.companion)<=1 && unsigned(m.fixed)<=1 && unsigned(m.order)<32,
                "invalid saved member");
        for(int j=0;j<i;j++) require(!m.id || m.id!=p.members[j].id,"duplicate saved member");
    }
}
Bytes readFile(const fs::path &path,int mode,Header &h) {
    std::ifstream f(path,std::ios::binary);
    require(bool(f),"save file missing or unreadable");
    require(bool(f.read(reinterpret_cast<char *>(&h),sizeof h)),"incomplete save header");
    validate(h,mode);
    Bytes b(h.bytes);
    if(!b.empty()) require(bool(f.read(reinterpret_cast<char *>(b.data()),h.bytes)),"incomplete game state");
    require(f.peek()==EOF && hash(h,b)==h.digest,"damaged save file");
    if(h.version==2) {
        q1_equipment_t gear;
        std::memcpy(&gear,b.data(),sizeof(gear));
        for(int i=0;i<Q1_SEATS;i++) {
            const auto &s=gear.seat[i];
            if(!s.member) continue;
            require(s.member==h.party.members[i].id && unsigned(s.force)<=10000 &&
                    unsigned(s.style)<64 && unsigned(s.holster)<=2 && unsigned(s.selected)<32 &&
                    unsigned(s.regen)<=600000 && unsigned(s.weapon)<256 && unsigned(s.weaponTime)<=600000 &&
                    unsigned(s.block)<=10000,"invalid saved Jedi loadout");
            for(int j=0;j<32;j++)
                require(unsigned(s.rank[j])<=8 && unsigned(s.duration[j])<=3600000 &&
                        unsigned(s.cooldown[j])<=3600000 && unsigned(s.ammo[j])<=100000,"invalid saved ability");
        }
    }
    return b;
}
}

