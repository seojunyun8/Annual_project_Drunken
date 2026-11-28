#include "Loading/MatchLoadingGameEngine.h"

#include "MoviePlayer.h"

bool UMatchLoadingGameEngine::IsRenderingSuspended() const
{
    IGameMoviePlayer* MoviePlayer = GetMoviePlayer();
    // MoviePlayer draws the video separately. Skip the normal scene render when
    // it is driving engine ticks so the renderer runs at most once per frame.
    // In UE 5.7, IsStartupMoviePlaying tracks playback through the final wait.
    // IsMovieCurrentlyPlaying only tracks the loading Slate thread.
    return Super::IsRenderingSuspended()
        || (MoviePlayer && MoviePlayer->IsStartupMoviePlaying() && MoviePlayer->GetMovieName() == LoadingMovieName);
}
