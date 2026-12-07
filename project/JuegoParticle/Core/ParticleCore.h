#pragma once

// ===============================================
// JuegoParticle Core の公開ヘッダ一括 include
//
// Core は DirectX / ImGui / エンジンに依存しない。
// 依存するのは C++20 標準ライブラリと nlohmann/json（.cpp 内のみ）だけ。
//
// 基本の使い方：
//   jparticle::AssetLibrary library;          // アセット置き場
//   library.LoadAll();
//   jparticle::ParticleWorld world(library);  // 再生中エフェクトの入れ物
//   auto h = world.PlaySystem("NS_SparkBurst", transform);
//   world.Update(dt);                         // 毎フレーム
//   world.ForEachEmitter(...);                // 描画側が粒子を読む
//
// 再生ごとの上書き：PlaySystem(name, transform, lifetime, EffectParams{...}) / SystemInstance::SetParams
// できごと（エフェクトの終了・「ゲームに知らせる」）：Update の後に world.GetEvents() を読む
//
// CPU / GPU（Emitter ごとに emitterSettings.simTarget で選ぶ）：
//   CPU … Core が粒を計算し、EmitterInstance::GetParticles() に持つ
//   GPU … Core は「いつ・どこに・何個出すか」（GpuStep）だけ記録し、粒の計算と描画は
//         ParticleRendererDX12 のコンピュートシェーダーが行う。ゲーム側の呼び出しはどちらでも同じ。
//         サブエミッタ（出す側）と「ゲームに知らせる」は GPU では効かない
// ===============================================
#include "ParticleMath.h"
#include "Curve.h"
#include "EffectParams.h"
#include "EmitterAsset.h"
#include "SystemAsset.h"
#include "Particle.h"
#include "EmitterInstance.h"
#include "SystemInstance.h"
#include "AssetLibrary.h"
#include "ParticleWorld.h"
#include "Serialization.h"
