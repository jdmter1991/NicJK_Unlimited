// OpenJK stops the game clock while the native player renders an in-game
// RoQ. Require a matching SET_VIDEO_PLAY and decoder start, never just audio.
'use strict';
function nativeMovie(r,line,t){
 if(!r.loaded)return;
 const set=/^DEBUG: .*?: set\( "SET_VIDEO_PLAY", "(?:video[\\/])?([\w.-]+?)(?:\.roq)?" \); \[\d+\]$/i.exec(line);
 if(set){
  r.movieRequest={name:set[1].toLowerCase(),at:t};
  return;
 }
 const start=/^trFMV::play\(\), playing (?:video[\\/])?([\w.-]+)\.roq$/i.exec(line);
 const hold=r.side==='nic'&&/^CAMPVIDEO hold -?\d+ -?\d+$/.test(line);
 const resume=r.side==='nic'&&/^CAMPVIDEO resume -?\d+ -?\d+$/.test(line);
 const playing=hold||(r.side==='sp'&&start&&r.movieRequest?.name===start[1].toLowerCase());
 if(playing&&r.movieRequest&&!r.movie&&t-r.movieRequest.at<=25000){
  r.movie={name:r.movieRequest.name,start:t};
  delete r.movieRequest;
  r.events.push(line);
 }else if(r.movie&&(resume||(r.side==='sp'&&/^(?:In-game Cinematic Stopped|finished cinematic)$/i.test(line)))){
  const ms=t-r.movie.start;
  (r.movies??=[]).push({name:r.movie.name,ms});
  r.movieMs=(r.movieMs||0)+ms;
  delete r.movie;
  r.lastFrame=t;
  r.events.push(line);
 }
}
function inputTimeout(r,t){
 if(!r.loaded)return false;
 return r.movie?t-r.movie.start>180000:t-r.lastFrame>25000;
}
module.exports={nativeMovie,inputTimeout};
