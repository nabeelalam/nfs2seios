// SPDX-License-Identifier: MIT
#include "ArtworkActivation.h"
#ifdef NFS_CLASSIC_UI
#include "SetupEmblemProvider.h"
#endif
#ifdef NFS_CLASSIC_BUNDLED_ART
#include "OwnedArtwork.h"
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
#include "BundlePrimaryManifest.inc"
#include "ManifestArtworkResidency.h"
extern "C" int nfs_history_art_load_bytes(std::vector<unsigned char>,char*,size_t);
namespace nfs_history_art_scope {void configureVerified(nfs_hd::ManifestArtworkResidency::Load);}
extern "C" int nfs_car_info_art_load_bytes(std::vector<unsigned char>,char*,size_t);
namespace nfs_car_info_art_scope {void configureVerified(nfs_hd::ManifestArtworkResidency::Load);}
extern "C" int nfs_track_info_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
namespace nfs_track_info_art_scope {void configureVerified(nfs_hd::ManifestArtworkResidency::Load);}

int nfs_intro_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
int nfs_credits_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
extern "C" int nfs_track_badge_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
extern "C" int nfs_player_photo_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
extern "C" int nfs_location_photo_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
extern "C" int nfs_class_picture_art_load_bytes(const std::vector<unsigned char>&,char*,size_t);
#endif
#include "WideMenuArtwork.h"
#include "ResultsBackdropArtwork.h"
#include "ClassicScreens/IntroArtworkLoader.h"
#include "ClassicScreens/IntroArtworkPin.h"
#include "ClassicScreens/IntroArtProvider.h"
#include "ClassicScreens/CreditsArtworkLoader.h"
#include "ClassicScreens/CreditsArtworkPin.h"
#include "ClassicScreens/CreditsArtProvider.h"
#include "ClassicScreens/TrackInfoArtworkLoader.h"
#include "ClassicScreens/TrackInfoArtworkPin.h"
#include "ClassicScreens/TrackInfoArtProvider.h"
#include "ClassicScreens/CarInfoArtworkLoader.h"
#include "ClassicScreens/CarInfoArtworkPin.h"
#include "ClassicScreens/CarInfoArtProvider.h"
#include "ClassicScreens/HistoryArtworkLoader.h"
#ifdef NFS_HISTORY_PANORAMA_CONFIG
#include "hd/HistoryPanoramaConfiguration.h"
#endif
#include "ClassicScreens/HistoryArtworkPin.h"
#include "ClassicScreens/HistoryArtProvider.h"
#include "ClassicScreens/VictoryArtworkLoader.h"
#include "ClassicScreens/VictoryArtworkPin.h"
#include "ClassicScreens/VictoryArtProvider.h"
#include "SlideshowStartup.h"
#ifdef NFS_SLIDESHOW_PANORAMA_CONFIG
#include "SlideshowPanoramaPack.h"
#include "hd/SlideshowPanoramaConfiguration.h"
#endif
#if defined(__has_include)
#if __has_include("hd/ClassicScreens/private/SlideshowFooterData.h")
#include "SlideshowFooterResource.h"
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
#include "ManifestSlideshowFooter.inc"
#endif
#include "hd/ClassicScreens/private/SlideshowFooterData.h"
#define NFS_PRIVATE_SLIDESHOW_FOOTER_PINS 1
#endif
#endif
#include "PlayerPhotoArtProvider.h"
#include "LocationPhotoArtProvider.h"
#include "LocationPhotoArtworkLoader.h"
#include "LocationPhotoArtworkPin.h"
#include "PlayerPhotoArtworkLoader.h"
#include "PlayerPhotoArtworkPin.h"
#include "TrackBadgeArtProvider.h"
#include "TrackBadgeArtworkLoader.h"
#include "TrackBadgeArtworkPin.h"
#include "ClassPictureArtProvider.h"
#include "ClassPictureArtworkLoader.h"
#include "ClassPictureArtworkPin.h"
#include "OpponentPreviewCatalogData.h"
#include <cstdio>
#endif
#include "BackgroundSceneCatalog.h"
#include "SoftwareFontBuiltin.h"
#include "AudioRuntimeCatalog.h"
#include <cstdlib>
#include <memory>
#ifdef NFS_HD_ARTWORK_CONFIG_HEADER
#include NFS_HD_ARTWORK_CONFIG_HEADER
#endif
#ifndef NFS_HD_ARTWORK_SHA256
#define NFS_HD_ARTWORK_SHA256 ""
#endif
namespace nfs_hd {
namespace {
// Intentional process-lifetime ownership matches the immutable C provider ABI.
// Allocate this holder before installation; assigning a shared_ptr cannot throw.
std::shared_ptr<const ArtworkPack>& retained(){static auto*p=new std::shared_ptr<const ArtworkPack>;return *p;}
#ifdef NFS_CLASSIC_UI
std::shared_ptr<const SetupEmblemProvider>&retainedSetupEmblems(){static auto*p=new std::shared_ptr<const SetupEmblemProvider>;return *p;}
#endif
bool enableVariable(const char*name)noexcept{
#ifdef _WIN32
 return _putenv_s(name,"1")==0;
#else
 return setenv(name,"1",1)==0;
#endif
}
bool enableScene()noexcept{
 if(!enableVariable("NFS_PRIVATE_BACKGROUND_SCENE_HD"))return false;
#ifdef NFS_CLASSIC_UI
 const char*names[]={"NFS_PRIVATE_LOADSAVE_HD","NFS_PRIVATE_LOADSAVE_WORD_ART","NFS_PRIVATE_LOADSAVE_FULLSCENE","NFS_PRIVATE_RECORDS_HD","NFS_PRIVATE_STATS_UI","NFS_PRIVATE_RESULTS_HD","NFS_PRIVATE_VICTORY_HD","NFS_PRIVATE_LOADING_UI","NFS_PRIVATE_TRACK_INFO_UI","NFS_PRIVATE_CAR_INFO_UI","NFS_PRIVATE_HISTORY_UI","NFS_PRIVATE_INTRO_UI","NFS_PRIVATE_CREDITS_UI","NFS_PRIVATE_LOADSAVE_CHILD_UI"};
 for(const auto*name:names)if(!enableVariable(name))return false;
#endif
 return true;
}
int hex(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
bool pin(Digest&d){const char*s=NFS_HD_ARTWORK_SHA256;for(unsigned k=0;k<64;++k)if(!s[k]||hex(s[k])<0)return false;if(s[64])return false;for(unsigned k=0;k<32;++k)d[k]=uint8_t(hex(s[2*k])*16+hex(s[2*k+1]));return true;}
}
static bool installArtworkPack(std::shared_ptr<const ArtworkPack>pack,const Digest&expected)noexcept{
    try{
        auto&owner=retained();if(owner)return owner->digest()==expected&&enableScene();
        if(nfs_hd_art_provider_available())return false;
        if(!pack)return false;
        if(!nfs_background_scene_runtime::installCatalog(pack->catalog()))return false;
        const auto provider=pack->provider();if(!nfs_hd_install_art_provider(&provider))return false;
        owner=std::move(pack);
        // Retain ownership before publishing optional borrowed mark pixels.
        // A missing/sealed mark registry preserves originals, not valid scenes.
        auto marks=owner->nativeMarkProvider();
#ifdef NFS_CLASSIC_UI
        auto&setup=retainedSetupEmblems();setup=SetupEmblemProvider::create(owner);
        if(setup)marks=setup->provider();
#endif
        if(marks.schema)(void)nfs_hd_install_native_mark_provider(&marks);
        const auto feedback=owner->feedbackBackdropProvider();
        if(feedback.schema)(void)nfs_hd_install_feedback_modal_backdrop_art_provider(&feedback);
        const auto audio=owner->audioArtProvider();
        if(audio.schema&&nfs_hd_install_audio_art_provider(&audio)){
            NfsAudioArt art{};const auto*metadata=owner->audioSourceIdentities();
            if(metadata&&audio.atlas(audio.user,&art)){
                nfs_audio_runtime::Digest expectedArt{};std::copy_n(art.sha256,32,expectedArt.begin());
                auto trusted=nfs_audio_runtime::TrustedAssets::create(*metadata,owner->catalog()->mapSha,art,expectedArt);
                if(trusted)(void)nfs_audio_runtime::installTrustedAssets(std::move(trusted));
            }
        }
        return enableScene();
    }catch(...){return false;}
}
bool activateArtworkPack(const std::string&root,const Digest&expected)noexcept{try{if(retained())return retained()->digest()==expected&&enableScene();if(nfs_hd_art_provider_available())return false;return installArtworkPack(ArtworkPack::loadFile(root+"/gamedata/remaster.nfshd",expected),expected);}catch(...){return false;}}

bool requiredArtworkReady()noexcept{
#ifdef NFS_REQUIRE_LOCATION_PHOTO_ARTWORK
 return nfs_location_photo_art_generation()!=0;
#else
 return true;
#endif
}
bool activateConfiguredArtwork(const std::string&root,const std::string&bundledTemplate)noexcept{
 // Called by app startup before GameSession creates a worker. Font failure is
 // optional and cannot change existing artwork-pack or original-rendering paths.
 (void)nfs_soft::installFontCatalog(nfs_soft::createBuiltinFontCatalog());
 Digest d{};if(!pin(d))return false;
#if defined(NFS_CLASSIC_BUNDLED_ART) && defined(NFS_PRIVATE_BUNDLE_MANIFEST)
 Catalog localCatalog{};
 bool activated=false;
 try{activated=installArtworkPack(loadManifestPrimary(root,bundledTemplate,d,localCatalog),d);}catch(...){}
#else
 bool activated=activateArtworkPack(root,d);
#endif
#ifdef NFS_CLASSIC_BUNDLED_ART
#ifndef NFS_PRIVATE_BUNDLE_MANIFEST
 if(!activated&&!bundledTemplate.empty())activated=installArtworkPack(loadBundledOwnedArtwork(root,bundledTemplate,d),d);
#endif
 if(activated){
  try{
   const auto slash=bundledTemplate.find_last_of("/\\");
   const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
   // Clear optional startup routing before installing this activation's exact pin.
   nfs_slideshow::setStartupPanoramas({});
#ifdef NFS_SLIDESHOW_PANORAMA_CONFIG
   auto panoramas=std::make_shared<nfs_slideshow_panorama::Registry>();
   nfs_slideshow_panorama::Digest panoramaSha{};
   std::copy(nfsSlideshowPanoramaSha,nfsSlideshowPanoramaSha+32,panoramaSha.begin());
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   const auto& panoramaRecord=localCatalog.at(17);
   const bool panoramaBound=panoramaRecord.size==nfsSlideshowPanoramaBytes && panoramaRecord.digest==panoramaSha;
#else
   const bool panoramaBound=true;
#endif
   if(panoramaBound && nfsSlideshowPanoramaDelivery[0]=='N'&&nfs_slideshow_panorama::loadPack(directory+"slideshow-panorama.ownedz",panoramaSha,nfsSlideshowPanoramaBytes,*panoramas))
    nfs_slideshow::setStartupPanoramas(std::move(panoramas));
#endif
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   // This resource is consumed by independently pinned image records. Preserve
   // random access and enforce each exact compressed/decoded identity on use.
   const auto slideshow=fs::path(bundledTemplate).parent_path()/"slideshow-ui.ownedz";
   std::error_code slideshowError;
   const auto slideshowStatus=fs::symlink_status(slideshow,slideshowError);
   const bool slideshowRegular=!slideshowError && fs::is_regular_file(slideshowStatus);
   const auto slideshowBytes=slideshowRegular?fs::file_size(slideshow,slideshowError):0;
   nfs_slideshow::setStartup(!slideshowError && slideshowRegular &&
       slideshowBytes==localCatalog.at(18).size?slideshow.string():std::string{});
#else
   const char*overridePath=std::getenv("NFS_PRIVATE_SLIDESHOW_PACK");
   const char*preview=std::getenv("NFS_PRIVATE_SLIDESHOW_PREVIEW");
   nfs_slideshow::setStartup(overridePath&&*overridePath?overridePath:directory+"slideshow-ui.ownedz",preview&&preview[0]=='1'&&!preview[1]);
#endif
#ifdef NFS_PRIVATE_SLIDESHOW_FOOTER_PINS
   // Private generated identities, never routing read from an untrusted pack.
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   nfs_slideshow::setStartupFooters({});
   auto footer=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,16,
       "slideshow-footer.ownedz",nfs_slideshow_footer_private::fileBytes);
   if(footer){
    struct FooterBuffer:std::streambuf{
     explicit FooterBuffer(std::vector<unsigned char>& bytes){
      auto* start=reinterpret_cast<char*>(bytes.data());
      setg(start,start,start+bytes.size());
     }
     pos_type seekoff(off_type offset,std::ios_base::seekdir direction,std::ios_base::openmode mode) override{
      if(mode!=std::ios_base::in)return pos_type(off_type(-1));
      const auto base=direction==std::ios_base::beg?0:direction==std::ios_base::end?egptr()-eback():gptr()-eback();
      if(offset < -base || offset > (egptr()-eback())-base)return pos_type(off_type(-1));
      setg(eback(),eback()+base+offset,egptr());
      return pos_type(base+offset);
     }
    } buffer(*footer);
    std::istream stream(&buffer);
    nfs_slideshow::setStartupFooters(nfs_slideshow_footer::loadManifestResource(
        stream,nfs_slideshow_footer_private::fileBytes,nfs_slideshow_footer_private::images,
        sizeof(nfs_slideshow_footer_private::images)/sizeof(nfs_slideshow_footer_private::images[0]),
        nfs_slideshow_footer_private::bindings()));
   }
#else
   const auto footerPath=directory+"slideshow-footer.ownedz";
   nfs_slideshow::setStartupFooters(nfs_slideshow_footer::loadResource(
       footerPath.c_str(),nfs_slideshow_footer_private::fileBytes,
       nfs_slideshow_footer_private::images,
       sizeof(nfs_slideshow_footer_private::images)/sizeof(nfs_slideshow_footer_private::images[0]),
       nfs_slideshow_footer_private::bindings()));
#endif
#endif
  }catch(...){}
 }
 if(activated){
  try{
   NfsWideMenuLayers existing{};
   if(!nfs_wide_menu_layers(0,&existing)){
    const auto slash=bundledTemplate.find_last_of("/\\");
    const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
    auto wide=std::make_unique<WideMenuArtwork>();
    if(wide->load(directory+"wide-menu-ui.ownedz")){
     const auto a=wide->layers(0),b=wide->layers(1);
     const NfsWideMenuLayers layers[2]={{a.width,a.height,a.map,a.panel},{b.width,b.height,b.map,b.panel}};
     if(nfs_wide_menu_install_layers(layers)) (void)wide.release(); // Immutable process-lifetime provider.
    }
   }
  }catch(...){}
 }
 if(activated){
  try{
   NfsResultsBackdropImage image{};
   if(!nfs_results_backdrop_image(0,&image)){
    const auto slash=bundledTemplate.find_last_of("/\\");
    const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
    (void)loadResultsBackdrops(directory+"results-backdrop-ui.ownedz");
   }
  }catch(...){}
 }
 if(activated&&!nfs_intro_art_generation()){
  try{const auto slash=bundledTemplate.find_last_of("/\\");const std::string intro=slash==std::string::npos?root+"/gamedata/"+NFS_INTRO_ARTWORK_FILENAME:bundledTemplate.substr(0,slash+1)+NFS_INTRO_ARTWORK_FILENAME;char error[128]{};
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,12,NFS_INTRO_ARTWORK_FILENAME,NFS_INTRO_ARTWORK_FILE_BYTES);
   const bool loaded=bytes && nfs_intro_art_load_bytes(*bytes,error,sizeof error);
#else
   const bool loaded=nfs_intro_art_load_file(intro.c_str(),error,sizeof error);
#endif
   if(!loaded)std::fprintf(stderr,"Optional intro artwork: %s\n",error[0]?error:"Bundle verification failed");
  }catch(...){}
 }

 // Load before the game worker starts; never enable an incomplete resource set.
 if(activated){
  try{
   if(!nfs_credits_art_generation()){
    const auto slash=bundledTemplate.find_last_of("/\\");
    const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
    char error[128]{};
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
    const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,3,NFS_CREDITS_ARTWORK_FILENAME,NFS_CREDITS_ARTWORK_FILE_BYTES);
    const bool loaded=bytes && nfs_credits_art_load_bytes(*bytes,error,sizeof error);
#else
    const bool loaded=nfs_credits_art_load_file((directory+NFS_CREDITS_ARTWORK_FILENAME).c_str(),error,sizeof error);
#endif
    if(!loaded)std::fprintf(stderr,"Optional Credits artwork: %s\n",error[0]?error:"Bundle verification failed");
   }
   const char*overrideMode=std::getenv("NFS_PRIVATE_CREDITS_WHOLE");
   if(nfs_credits_art_generation()&&!overrideMode)(void)enableVariable("NFS_PRIVATE_CREDITS_WHOLE");
  }catch(...){}
 }

 // Register metadata before worker creation; decode only the selected victory image.
 if(activated&&!nfs_victory_art_generation()){
  try{const auto slash=bundledTemplate.find_last_of("/\\");const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);char error[128]{};
   if(nfs_victory_art_load_bundled_file((directory+NFS_VICTORY_ARTWORK_FILENAME).c_str(),error,sizeof error)){
    if(!std::getenv("NFS_PRIVATE_VICTORY_ART_PROOF"))(void)enableVariable("NFS_PRIVATE_VICTORY_ART_PROOF");
   }else std::fprintf(stderr,"Optional Victory artwork: %s\n",error);
  }catch(...){}
 }

 // Source authority is independent of authored image records. Hash the actual
 // original compressed archive; the live collector separately verifies decoded
 // archive/source bytes and precise native consumption before presentation.
 if(activated&&!nfs_opponent_preview_source::acquire()){
  Digest actual{};
  if(readOwnerArchiveDigest(root,actual))
   (void)nfs_opponent_preview_source::install(nfs_opponent_preview_catalog::catalog(),actual);
 }
 if(activated&&NFS_CLASS_PICTURE_ARTWORK_SHA256[0]&&!nfs_class_picture_art_generation()){
  try{
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   char error[128]{};
   const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,1,NFS_CLASS_PICTURE_ARTWORK_FILENAME,NFS_CLASS_PICTURE_ARTWORK_FILE_BYTES);
   if(bytes && nfs_class_picture_art_load_bytes(*bytes,error,sizeof error))
    std::fprintf(stderr,"Local manifest pack activated: class_picture\n");
   else std::fprintf(stderr,"Local manifest pack unavailable: class_picture (%s)\n",bytes?error:"verification failed");
#else
   const auto slash=bundledTemplate.find_last_of("/\\");const std::string classPicture=slash==std::string::npos?root+"/gamedata/"+NFS_CLASS_PICTURE_ARTWORK_FILENAME:bundledTemplate.substr(0,slash+1)+NFS_CLASS_PICTURE_ARTWORK_FILENAME;char error[128]{};
   if(!nfs_class_picture_art_load_file(classPicture.c_str(),error,sizeof error))std::fprintf(stderr,"Optional class-picture artwork: %s\n",error);
#endif
  }catch(...){}
 }
 // An empty pin deliberately disables unfinished track-info artwork. Install
 // immutable scene assets before the worker can seal their provider registry.
 if(activated&&NFS_TRACK_INFO_ARTWORK_SHA256[0]){
  try{
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   const auto directory=fs::path(bundledTemplate).parent_path();
   nfs_track_info_art_scope::configureVerified([directory,localCatalog](char* error,size_t capacity){
    const auto bytes=readManifestPack(directory,localCatalog,20,NFS_TRACK_INFO_ARTWORK_FILENAME,NFS_TRACK_INFO_ARTWORK_FILE_BYTES);
    if(!bytes){if(error && capacity)std::snprintf(error,capacity,"manifest verification failed");return 0;}
    const int loaded=nfs_track_info_art_load_bytes(*bytes,error,capacity);
    if(loaded)std::fprintf(stderr,"Local manifest pack activated: track_info\n");
    return loaded;
   });
#else
   const auto slash=bundledTemplate.find_last_of("/\\");
   const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
   nfs_track_info_art_scope::configure(directory+NFS_TRACK_INFO_ARTWORK_FILENAME);
#endif
  }catch(...){}
 }
 if(activated&&NFS_CAR_INFO_ARTWORK_SHA256[0]){
  try{
   const auto slash=bundledTemplate.find_last_of("/\\");
   const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   const auto manifestDirectory=fs::path(bundledTemplate).parent_path();
   nfs_car_info_art_scope::configureVerified([manifestDirectory,localCatalog](char* error,size_t capacity){
    auto bytes=readManifestPack(manifestDirectory,localCatalog,0,NFS_CAR_INFO_ARTWORK_FILENAME,NFS_CAR_INFO_ARTWORK_FILE_BYTES,128u*1024u*1024u);
    if(!bytes){if(error && capacity)std::snprintf(error,capacity,"manifest verification failed");return 0;}
    const int loaded=nfs_car_info_art_load_bytes(std::move(*bytes),error,capacity);
    if(loaded)std::fprintf(stderr,"Local manifest pack activated: car_info\n");
    return loaded;
   });
#else
   nfs_car_info_art_scope::configure(directory+NFS_CAR_INFO_ARTWORK_FILENAME);
#endif
  }catch(...){}
 }
 if(activated&&NFS_HISTORY_ARTWORK_SHA256[0]){
  try{
   const auto slash=bundledTemplate.find_last_of("/\\");
   const std::string directory=slash==std::string::npos?root+"/gamedata/":bundledTemplate.substr(0,slash+1);
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   const auto manifestDirectory=fs::path(bundledTemplate).parent_path();
   nfs_history_art_scope::configureVerified([manifestDirectory,localCatalog](char* error,size_t capacity){
    auto bytes=readManifestPack(manifestDirectory,localCatalog,11,NFS_HISTORY_ARTWORK_FILENAME,NFS_HISTORY_ARTWORK_FILE_BYTES);
    if(!bytes){if(error && capacity)std::snprintf(error,capacity,"manifest verification failed");return 0;}
    const int loaded=nfs_history_art_load_bytes(std::move(*bytes),error,capacity);
    if(loaded)std::fprintf(stderr,"Local manifest pack activated: history\n");
    return loaded;
   });
#else
   nfs_history_art_scope::configure(directory+NFS_HISTORY_ARTWORK_FILENAME);
#endif
#ifdef NFS_HISTORY_PANORAMA_CONFIG
   for(const auto&entry:nfsConfiguredHistoryPanoramas){
    std::array<unsigned char,32>trusted{};for(unsigned k=0;k<32;++k)trusted[k]=entry.sha[k];
    (void)nfs_history_art_scope::configurePanorama(entry.source,directory+entry.filename,trusted);
   }
#endif
  }catch(...){}
 }
 if(activated&&NFS_PLAYER_PHOTO_ARTWORK_SHA256[0]&&!nfs_player_photo_art_generation()){
  try{
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   char error[128]{};
   const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,14,NFS_PLAYER_PHOTO_ARTWORK_FILENAME,NFS_PLAYER_PHOTO_ARTWORK_FILE_BYTES);
   if(bytes && nfs_player_photo_art_load_bytes(*bytes,error,sizeof error))
    std::fprintf(stderr,"Local manifest pack activated: player_photo\n");
   else std::fprintf(stderr,"Local manifest pack unavailable: player_photo (%s)\n",bytes?error:"verification failed");
#else
   const auto slash=bundledTemplate.find_last_of("/\\");const std::string playerPhoto=slash==std::string::npos?root+"/gamedata/"+NFS_PLAYER_PHOTO_ARTWORK_FILENAME:bundledTemplate.substr(0,slash+1)+NFS_PLAYER_PHOTO_ARTWORK_FILENAME;char error[128]{};
   if(!nfs_player_photo_art_load_file(playerPhoto.c_str(),error,sizeof error))std::fprintf(stderr,"Optional player-photo artwork: %s\n",error);
#endif
  }catch(...){}
 }
 if(activated&&NFS_LOCATION_PHOTO_ARTWORK_SHA256[0]&&!nfs_location_photo_art_generation()){
  try{
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   char error[128]{};
   const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,13,NFS_LOCATION_PHOTO_ARTWORK_FILENAME,NFS_LOCATION_PHOTO_ARTWORK_FILE_BYTES);
   if(bytes && nfs_location_photo_art_load_bytes(*bytes,error,sizeof error))
    std::fprintf(stderr,"Local manifest pack activated: location_photo\n");
   else std::fprintf(stderr,"Local manifest pack unavailable: location_photo (%s)\n",bytes?error:"verification failed");
#else
   const auto slash=bundledTemplate.find_last_of("/\\");const std::string locationPhoto=slash==std::string::npos?root+"/gamedata/"+NFS_LOCATION_PHOTO_ARTWORK_FILENAME:bundledTemplate.substr(0,slash+1)+NFS_LOCATION_PHOTO_ARTWORK_FILENAME;char error[128]{};
   if(!nfs_location_photo_art_load_file(locationPhoto.c_str(),error,sizeof error))std::fprintf(stderr,"Location-photo artwork: %s\n",error);
#endif
  }catch(...){}
 }
 if(activated&&NFS_TRACK_BADGE_ARTWORK_SHA256[0]&&!nfs_track_badge_art_generation()){
  try{
#ifdef NFS_PRIVATE_BUNDLE_MANIFEST
   char error[128]{};
   const auto bytes=readManifestPack(fs::path(bundledTemplate).parent_path(),localCatalog,19,NFS_TRACK_BADGE_ARTWORK_FILENAME,NFS_TRACK_BADGE_ARTWORK_FILE_BYTES);
   if(bytes && nfs_track_badge_art_load_bytes(*bytes,error,sizeof error))
    std::fprintf(stderr,"Local manifest pack activated: track_badge\n");
   else std::fprintf(stderr,"Local manifest pack unavailable: track_badge (%s)\n",bytes?error:"verification failed");
#else
   const auto slash=bundledTemplate.find_last_of("/\\");const std::string trackBadge=slash==std::string::npos?root+"/gamedata/"+NFS_TRACK_BADGE_ARTWORK_FILENAME:bundledTemplate.substr(0,slash+1)+NFS_TRACK_BADGE_ARTWORK_FILENAME;char error[128]{};
   if(!nfs_track_badge_art_load_file(trackBadge.c_str(),error,sizeof error))std::fprintf(stderr,"Optional track-badge artwork: %s\n",error);
#endif
  }catch(...){}
 }

#else
 (void)bundledTemplate;
#endif
 return activated;
}
bool activateConfiguredArtwork(const std::string&root)noexcept{return activateConfiguredArtwork(root,std::string());}

}
