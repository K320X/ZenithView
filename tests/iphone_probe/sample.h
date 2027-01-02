// Deterministic, bounded selection. All identifying data stays in this process.
#pragma once
#include "transfer.h"
#include "profiles.h"
#include <psapi.h>
namespace study {
struct Plan {
    Item first;
    optional<Verified> ref;
    unsigned confirmations=0,resolved=0,stable=0,seekable=0,relisted=0;
};
inline vector<Plan> select(const Scan& s,bool large) {
    vector<Plan> samples;
    uint64_t remaining=large?largeLimit:sampleLimit;
    auto eligible=[&](const Item& x){
        if(!x.size || !*x.size || *x.size>remaining || x.id.empty() || x.name.empty()) return false;
        return std::none_of(samples.begin(),samples.end(),[&](const Plan& p){return p.first.id==x.id;});
    };
    auto add=[&](const Item& x){ remaining-=*x.size; samples.push_back(Plan{x,{}}); };
    auto pick=[&](auto matches){
        for(const auto& x:s.files) if(eligible(x) && matches(x)){ add(x); return true; }
        return false;
    };
    if(large){
        pick([](const Item& x){return x.video() && *x.size>boundary;});
        return samples;
    }
    // A matching stem is a reason to include both components, never proof of a Live Photo.
    for(const auto& photo:s.files){
        if(!eligible(photo) || !photo.image() || photo.parent.empty() || photo.stem().empty()) continue;
        auto pair=std::find_if(s.files.begin(),s.files.end(),[&](const Item& mov){
            return eligible(mov) && mov.video() && mov.parent==photo.parent && mov.stem()==photo.stem() &&
                *mov.size<=remaining-*photo.size;
        });
        if(pair!=s.files.end()){ add(photo); add(*pair); break; }
    }
    if(samples.empty()){
        if(!pick([](const Item& x){return x.ext()==L".heic";}))
            pick([](const Item& x){return x.image();});
        pick([](const Item& x){return x.video();});
    }
    pick([&](const Item& x){
        return x.image() && (samples.empty() || x.ext()!=samples.front().first.ext());
    });
    pick([&](const Item& x){
        if(!x.sidecar() || x.parent.empty()) return false;
        return std::any_of(samples.begin(),samples.end(),[&](const Plan& p){
            return x.parent==p.first.parent && x.stem()==p.first.stem();
        });
    });
    return samples;
}

inline bool uniquePuid(const Scan& s,const Item& x) {
    return !x.puid.empty() && std::count_if(s.files.begin(),s.files.end(),[&](const Item& f){
        return x.puid==f.puid;
    })==1;
}
inline optional<Item> uniqueCandidate(const Scan& scan,const Item& prior){
    optional<Item> match;
    for(const auto& x:scan.files) if(x.sameMetadata(prior)){
        if(match) return {};
        match=x;
    }
    return match;
}
inline Item afterReplug(const Scan& first,const Scan& fresh,Plan& p){
    ensure(!fresh.errors && !fresh.files.empty(),"reconnect-access-or-listing");
    // On the physical iPhone all three PUIDs changed on unplug. Even an old
    // PUID that reappears may now belong to a different file. It cannot
    // break a tie or override a unique candidate. verifyOne checks its bytes.
    ensure(uniqueCandidate(first,p.first).has_value(),"ambiguous-before-reconnect");
    auto match=uniqueCandidate(fresh,p.first);
    ensure(match.has_value(),"ambiguous-after-reconnect");
    if(match->puid==p.first.puid && uniquePuid(first,p.first) && uniquePuid(fresh,p.first))
        ++p.relisted;
    return *match;
}
template<class Source>
Item resolve(Source& session,const Scan& first,optional<Scan>& fallback,Plan& p) {
    if(uniquePuid(first,p.first)){
        try {
            auto x=session.lookup(p.first.puid);
            if(x && x->puid==p.first.puid && x->sameMetadata(p.first)){
                ++p.resolved;
                return *x;
            }
        } catch(Failure e){ report(e); }
    }
    // Diagnostic fallback: only one candidate in a fresh bounded scan and a full byte check later.
    if(!fallback) fallback=session.sampleListing();
    ensure(!fallback->errors,"incomplete-rescan");
    auto candidate=uniqueCandidate(*fallback,p.first);
    ensure(candidate.has_value(),"ambiguous-or-missing-candidate");
    return *candidate;
}

template<class Source>
Verified transfer(Source& session,const Item& x,uint64_t limit,bool& seekable){
    auto attr=session.resourceSize(x);
    auto expected=expectedSize(x,attr,limit);
    Temporary out;
    DWORD hint=0;
    auto result=[&]{
        auto source=session.open(x,hint);
        auto result=pump(*source.Get(),out,expected,hint);
        // Opening a second MTP stream just to seek can leave an unread transfer on the device.
        // Probe only after consuming the original stream, on the very same handle.
        try {
            checkSeeking(*source.Get(),result);
            seekable=true;
        } catch(Failure e){
            std::cout<<" seek=unverified ";
            report(e);
        }
        return result;
    }();
    auto current=session.item(x.id);
    ensure(x.sameMetadata(current) && x.puid==current.puid && x.parent==current.parent,"source-changed");
    std::cout<<" attribute_size="<<(attr?"matched":"unavailable")<<" header="<<result.signature;
    return result;
}
template<class Source>
void verifyOne(Source& session,const Item& x,Plan& p,uint64_t limit){
    auto start=GetTickCount64();
    bool seekable=false;
    auto result=transfer(session,x,limit,seekable);
    bool repeat=p.ref.has_value();
    if(repeat) ensure(result.digest==p.ref->digest,"changed-source-hash");
    else p.ref=std::move(result);
    ++p.confirmations;
    if(!x.puid.empty() && x.puid==p.first.puid) ++p.stable;
    std::cout<<" disk_hash=OK repeat="<<repeat<<" ms="<<(GetTickCount64()-start);
    if(seekable) ++p.seekable;
    std::cout<<" seek_ok="<<seekable<<'\n';
}
template<class Source,class AfterBlock>
void interrupt(Source& session,const Item& x,AfterBlock afterBlock){
    // Leave an incomplete temporary. Close the stream, release the whole session, then retry from zero.
    ensure(x.size && *x.size>=2,"too-small-to-interrupt");
    DWORD hint=0;
    auto stream=session.open(x,hint);
    ULONG ask=ULONG(std::min<uint64_t>(minBlock,*x.size/2));
    vector<BYTE> b(ask);
    Temporary out;
    ULONG n=0;
    check(stream->Read(b.data(),ask,&n),"partial-read");
    ensure(n && n<=ask && n<*x.size,"not-a-partial");
    out.write(b.data(),n);
    std::cout<<"partial=unconfirmed\n";
    try { afterBlock(); }
    catch(Failure e){
        // If the operator did not unplug the phone, do not abandon an open MTP read.
        // Drain only the rest of the same bounded item, without confirming a partial.
        if(std::string(e.stage)=="disconnect-timeout"){
            uint64_t remaining=*x.size-n;
            while(remaining){
                ULONG request=ULONG(std::min<uint64_t>(remaining,b.size()));
                ULONG received=0;
                auto hr=stream->Read(b.data(),request,&received);
                if(FAILED(hr) || !received || received>request) break;
                remaining-=received;
                if(hr==S_FALSE) break;
            }
        }
        throw;
    }
}
inline void waitForConnection(bool present,const wstring& originalId){
    std::cout<<(present?"USB_WAIT_RECONNECT reconnect the same unlocked phone within 120s\n"
                       :"USB_WAIT_UNPLUG unplug the phone now for at least 3s\n");
    const auto start=GetTickCount64();
    while(GetTickCount64()-start<120000){
        Sleep(1000);
        auto active=appleDevices();
        const bool connected=std::find(active.begin(),active.end(),originalId)!=active.end();
        if(connected==present){
            std::cout<<(present?"USB_RECONNECT_OBSERVED\n":"USB_DISCONNECT_OBSERVED\n");
            if(present) Sleep(4500);
            return;
        }
    }
    throw Failure{present?"reconnect-timeout":"disconnect-timeout",HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
}
inline int run(const std::string& mode,bool selected,const optional<Profile>& profile){
    const bool large=mode=="large",replug=mode=="reconnect";
    const auto originalId=profile ? profile->match(appleDevices()) : onePhone(selected ? selectedPhone() : L"");
    wstring serial;
    Scan first;
    vector<Plan> plans;
    bool interrupted=false,unplugged=false;
    unsigned totalErrors=0;
    const unsigned sessions=3;
    for(unsigned attempt=1;attempt<=sessions;++attempt){
        if(replug && attempt==3){
            ensure(unplugged,"disconnect-not-observed");
            waitForConnection(true,originalId);
        }
        auto pnp=attempt==1 ? originalId : onePhone(lower(originalId));
        ensure(originalId==pnp,"device-identity-uncertain");
        Session session(pnp);
        if(profile) profile->verify(session.serial);
        if(attempt==1) serial=session.serial;
        ensure(!replug || !serial.empty(),"reconnect-needs-device-identity");
        ensure(session.serial==serial,"different-device");
        std::cout<<"session="<<attempt<<" model=iPhone protocol="<<session.protocol
                 <<" read_only=1 serial_available="<<!serial.empty()<<'\n';
        if(attempt==1){
            first=session.sampleListing();
            summarize(first);
            if(first.files.empty()){
                if(first.errors){
                    std::cout<<"status=incomplete-enumeration\n";
                    return 4;
                }
                std::cout<<"status=waiting-for-access-or-empty-library\n";
                return 3;
            }
            if(mode=="inspect") return first.errors?4:0;
            plans=select(first,large);
            ensure(!plans.empty(),large?"no-large-video-in-sample":"no-eligible-sample");
            std::cout<<"selected="<<plans.size()<<" scope="<<(large?"large-video":"small")<<'\n';
            totalErrors=first.errors;
        }
        optional<Scan> fallback;
        if(replug && attempt==3){
            // A cold PUID lookup may block in the provider. Prime a bounded listing and
            // compare candidates in that listing. All matches must pass the full digest check.
            std::cout<<"bounded-reconnect-listing\n";
            fallback=session.sampleListing();
            summarize(*fallback);
        }
        optional<Item> toInterrupt;
        for(size_t i=0;i<plans.size();++i){
            auto& p=plans[i];
            std::cout<<"sample="<<i+1<<" format="<<p.first.kind();
            try {
                auto x=attempt==1 ? p.first :
                       (replug && attempt==3) ? afterReplug(first,*fallback,p) :
                       resolve(session,first,fallback,p);
                std::cout<<" puid_present="<<!x.puid.empty()<<" id_changed="<<(x.id!=p.first.id);
                verifyOne(session,x,p,large?largeLimit:sampleLimit);
                if(attempt==2 && (!toInterrupt || (x.video() && !toInterrupt->video()) ||
                   (x.video()==toInterrupt->video() && x.size>toInterrupt->size))) toInterrupt=x;
            } catch(Failure e){++totalErrors; std::cout<<" unverified "; report(e);}
        }
        if(attempt==2 && toInterrupt && replug) {
            try {
                std::cout<<"interrupt_format="<<toInterrupt->kind()<<' ';
                interrupt(session,*toInterrupt,[&]{
                    if(replug){ waitForConnection(false,originalId); unplugged=true; }
                });
                interrupted=true;
            }
            catch(Failure e){ ++totalErrors; report(e); }
        }
        // Destruction releases all WPD objects before rediscovering the phone.
    }
    bool complete=(!replug || interrupted) && !totalErrors;
    for(size_t i=0;i<plans.size();++i){
        auto& p=plans[i];
        complete=complete && p.confirmations==sessions;
        std::cout<<"summary sample="<<i+1<<" verified_reads="<<p.confirmations
                 <<" same_puid="<<p.stable<<" resolved_on_reopen="<<p.resolved
                 <<" relisted_after_replug="<<p.relisted
                 <<" seek_verified="<<p.seekable<<'\n';
    }
    std::cout<<"sample_consistent="<<complete<<" partial_then_restart="<<interrupted
             <<" usb_disconnect_observed="<<unplugged<<" errors="<<totalErrors
             <<" independent_original=untested\n";
    return complete?0:4;
}
} // namespace study
