#include "Game/JIPOptions.h"

#include "Game/JIPInput.h"

namespace JIPOptions
{
	const FIntPoint Resolutions[] = {
		FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080), FIntPoint(2560, 1440), FIntPoint(3840, 2160),
	};
	const int32 NumResolutions = UE_ARRAY_COUNT(Resolutions);
	const float FpsLimits[] = { 0.f, 60.f, 90.f, 120.f, 144.f, 165.f };
	const int32 NumFpsLimits = UE_ARRAY_COUNT(FpsLimits);
	const int32 TabOrder[NumTabs] = { TabSound, TabControls, TabKeys, TabHud, TabDisplay, TabColor, TabGraphics, TabGameplay };

	namespace
	{
		using FChoices = TArray<TPair<const TCHAR*, const TCHAR*>>;

		FItem MakeChoice(int32 Tab, const TCHAR* En, const TCHAR* Ja, const FChoices& Choices,
			float (*Get)(const FJIPOptions&), void (*Set)(FJIPOptions&, float), bool bDisplay = false,
			const TCHAR* HintEn = TEXT(""), const TCHAR* HintJa = TEXT(""))
		{
			FItem I;
			I.Tab = Tab; I.NameEn = En; I.NameJa = Ja; I.Kind = EKind::Choice; I.Choices = Choices;
			I.Min = 0.f; I.Max = static_cast<float>(Choices.Num() - 1); I.Step = 1.f;
			I.Get = Get; I.Set = Set; I.bDisplay = bDisplay; I.HintEn = HintEn; I.HintJa = HintJa;
			return I;
		}

		FItem MakeToggle(int32 Tab, const TCHAR* En, const TCHAR* Ja,
			float (*Get)(const FJIPOptions&), void (*Set)(FJIPOptions&, float), bool bDisplay = false,
			const TCHAR* HintEn = TEXT(""), const TCHAR* HintJa = TEXT(""))
		{
			FItem I;
			I.Tab = Tab; I.NameEn = En; I.NameJa = Ja; I.Kind = EKind::Toggle;
			I.Min = 0.f; I.Max = 1.f; I.Step = 1.f;
			I.Get = Get; I.Set = Set; I.bDisplay = bDisplay; I.HintEn = HintEn; I.HintJa = HintJa;
			return I;
		}

		FItem MakeSlider(int32 Tab, const TCHAR* En, const TCHAR* Ja, float Min, float Max, float Step, float DispScale, int32 Decimals, const TCHAR* Unit,
			float (*Get)(const FJIPOptions&), void (*Set)(FJIPOptions&, float), bool bDisplay = false,
			const TCHAR* HintEn = TEXT(""), const TCHAR* HintJa = TEXT(""))
		{
			FItem I;
			I.Tab = Tab; I.NameEn = En; I.NameJa = Ja; I.Kind = EKind::Slider;
			I.Min = Min; I.Max = Max; I.Step = Step; I.DispScale = DispScale; I.Decimals = Decimals; I.Unit = Unit;
			I.Get = Get; I.Set = Set; I.bDisplay = bDisplay; I.HintEn = HintEn; I.HintJa = HintJa;
			return I;
		}

		TArray<FItem> Build()
		{
			TArray<FItem> L;
			// ---------------- 画面 ----------------
			L.Add(MakeChoice(TabDisplay, TEXT("Language"), TEXT("言語"),
				{ { TEXT("日本語"), TEXT("日本語") }, { TEXT("English"), TEXT("English") }, { TEXT("简体中文"), TEXT("简体中文") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.Language < 0 ? 0 : O.Language); }, [](FJIPOptions& O, float V) { O.Language = static_cast<int32>(V); }, false,
				TEXT("Language of the game."), TEXT("ゲームの言語。")));
			L.Add(MakeChoice(TabDisplay, TEXT("Window mode"), TEXT("ウィンドウモード"),
				{ { TEXT("Windowed"), TEXT("ウィンドウ") }, { TEXT("Borderless fullscreen"), TEXT("ボーダーレス全画面") }, { TEXT("Fullscreen"), TEXT("全画面") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.WindowMode); }, [](FJIPOptions& O, float V) { O.WindowMode = static_cast<int32>(V); }, true));
			{
				FChoices Res;
				static const TCHAR* ResNames[] = { TEXT("1280 x 720"), TEXT("1600 x 900"), TEXT("1920 x 1080"), TEXT("2560 x 1440"), TEXT("3840 x 2160") };
				for (const TCHAR* N : ResNames) { Res.Add({ N, N }); }
				L.Add(MakeChoice(TabDisplay, TEXT("Resolution"), TEXT("画面サイズ"), Res,
					[](const FJIPOptions& O) { return static_cast<float>(O.ResolutionIndex); }, [](FJIPOptions& O, float V) { O.ResolutionIndex = static_cast<int32>(V); }, true,
					TEXT("Size of the window (or the screen in fullscreen)."), TEXT("ウィンドウの大きさ (全画面のときは画面の解像度)。")));
			}
			L.Add(MakeSlider(TabDisplay, TEXT("Render scale"), TEXT("描画の解像度"), 50.f, 100.f, 5.f, 1.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.ResolutionScale; }, [](FJIPOptions& O, float V) { O.ResolutionScale = V; }, false,
				TEXT("Lower = faster, but blurrier."), TEXT("下げると軽くなるが、ぼやける。")));
			L.Add(MakeToggle(TabDisplay, TEXT("VSync"), TEXT("垂直同期"),
				[](const FJIPOptions& O) { return O.bVSync ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bVSync = V > 0.5f; }));
			{
				FChoices Fps = { { TEXT("Unlimited"), TEXT("無制限") } };
				static const TCHAR* FpsNames[] = { TEXT("60"), TEXT("90"), TEXT("120"), TEXT("144"), TEXT("165") };
				for (const TCHAR* N : FpsNames) { Fps.Add({ N, N }); }
				L.Add(MakeChoice(TabDisplay, TEXT("FPS limit"), TEXT("FPS 上限"), Fps,
					[](const FJIPOptions& O) { return static_cast<float>(O.FpsLimitIndex); }, [](FJIPOptions& O, float V) { O.FpsLimitIndex = static_cast<int32>(V); }));
			}

			// ---------------- 色合い ----------------
			L.Add(MakeSlider(TabColor, TEXT("Brightness"), TEXT("明るさ"), -2.f, 2.f, 0.1f, 1.f, 1, TEXT(" EV"),
				[](const FJIPOptions& O) { return O.Brightness; }, [](FJIPOptions& O, float V) { O.Brightness = V; }, false,
				TEXT("Exposure. Raise it if the picture feels dark."), TEXT("露出。暗く感じるときは上げる。")));
			L.Add(MakeSlider(TabColor, TEXT("Color temperature"), TEXT("色温度"), 4000.f, 9000.f, 100.f, 1.f, 0, TEXT(" K"),
				[](const FJIPOptions& O) { return O.Warmth; }, [](FJIPOptions& O, float V) { O.Warmth = V; }, false,
				TEXT("Lower = bluer / cooler. Higher = more yellow / warmer."), TEXT("小さいほど青く(涼しく)、大きいほど黄色く(暖かく)なる。")));
			L.Add(MakeSlider(TabColor, TEXT("Saturation"), TEXT("彩度"), 0.5f, 1.5f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.Saturation; }, [](FJIPOptions& O, float V) { O.Saturation = V; }));
			L.Add(MakeSlider(TabColor, TEXT("Contrast"), TEXT("コントラスト"), 0.7f, 1.4f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.Contrast; }, [](FJIPOptions& O, float V) { O.Contrast = V; }));
			L.Add(MakeSlider(TabColor, TEXT("Vignette"), TEXT("周辺減光"), 0.f, 1.f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.Vignette; }, [](FJIPOptions& O, float V) { O.Vignette = V; }, false,
				TEXT("Darkens the screen edges."), TEXT("画面の四隅を暗くする。")));
			L.Add(MakeSlider(TabColor, TEXT("Bloom"), TEXT("ブルーム"), 0.f, 2.f, 0.1f, 1.f, 1, TEXT(""),
				[](const FJIPOptions& O) { return O.Bloom; }, [](FJIPOptions& O, float V) { O.Bloom = V; }, false,
				TEXT("Glow around bright lights."), TEXT("明るい光のにじみ。")));
			L.Add(MakeSlider(TabColor, TEXT("Film grain"), TEXT("フィルムグレイン"), 0.f, 0.3f, 0.01f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.FilmGrain; }, [](FJIPOptions& O, float V) { O.FilmGrain = V; }));

			// ---------------- 描画 ----------------
			L.Add(MakeChoice(TabGraphics, TEXT("Quality preset"), TEXT("品質プリセット"),
				{ { TEXT("Low"), TEXT("低") }, { TEXT("Medium"), TEXT("中") }, { TEXT("High"), TEXT("高") }, { TEXT("Ultra"), TEXT("最高") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.QualityPreset); }, [](FJIPOptions& O, float V) { ApplyPreset(O, static_cast<int32>(V)); }, false,
				TEXT("Sets every item below at once."), TEXT("下の項目をまとめて設定する。")));
			L.Add(MakeChoice(TabGraphics, TEXT("Shadows"), TEXT("影の品質"),
				{ { TEXT("Off"), TEXT("なし") }, { TEXT("Low"), TEXT("低") }, { TEXT("Medium"), TEXT("中") }, { TEXT("High"), TEXT("高") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.ShadowQuality); }, [](FJIPOptions& O, float V) { O.ShadowQuality = static_cast<int32>(V); }, false,
				TEXT("Soft shadows from the ceiling lights. A big part of the GPU cost."), TEXT("天井の照明の影。GPU の負荷の大きな部分。")));
			L.Add(MakeSlider(TabGraphics, TEXT("Card shadow range"), TEXT("カードの影の範囲"), 150.f, 500.f, 50.f, 1.f, 0, TEXT(" cm"),
				[](const FJIPOptions& O) { return O.CardShadowRange; }, [](FJIPOptions& O, float V) { O.CardShadowRange = V; }, false,
				TEXT("How far from you cards cast shadows."), TEXT("あなたの周り、どこまでのカードが影を落とすか。")));
			L.Add(MakeSlider(TabGraphics, TEXT("Card layers"), TEXT("カードの層の数"), 2.f, 6.f, 1.f, 1.f, 0, TEXT(""),
				[](const FJIPOptions& O) { return static_cast<float>(O.CardLayers); }, [](FJIPOptions& O, float V) { O.CardLayers = static_cast<int32>(V); }, false,
				TEXT("How many layers of cards are laid under the surface near you. More = a deeper pile, but heavier."), TEXT("あなたの近くで、表面の下に敷くカードの層の数。多いほど深く見えるが重い。")));
			L.Add(MakeSlider(TabGraphics, TEXT("Max cards"), TEXT("カードの最大枚数"), 20000.f, 200000.f, 10000.f, 1.f, 0, TEXT(""),
				[](const FJIPOptions& O) { return O.MaxCards; }, [](FJIPOptions& O, float V) { O.MaxCards = V; }, false,
				TEXT("Upper limit on cards drawn at once. If you dig a lot and go over it, the draw range shrinks automatically (the rest becomes the textured pile). Lower = lighter."),
				TEXT("同時に描くカードの上限。たくさん掘って超えたら、カードを描く距離を自動で縮める (残りは山のテクスチャで描く)。下げるほど軽い。")));
			{
				FItem Front = MakeSlider(TabGraphics, TEXT("Card range (ahead)"), TEXT("カードを描く距離 (前方)"), 400.f, 4000.f, 200.f, 1.f, 0, TEXT(" cm"),
					[](const FJIPOptions& O) { return O.CardRangeFront; }, [](FJIPOptions& O, float V) { O.CardRangeFront = V; }, false,
					TEXT("Cards are drawn only this far ahead of you; beyond that the pile is a flat textured surface. Lower = lighter, and it stops the card count growing when you tunnel."),
					TEXT("前方でカードを描く距離。それより遠くは、カード柄の山の面だけで描く。下げるほど軽く、トンネルを掘ってもカードが増え続けない。"));
				Front.MaxTextEn = TEXT("All"); Front.MaxTextJa = TEXT("すべて");
				L.Add(Front);
				FItem Back = MakeSlider(TabGraphics, TEXT("Card range (behind)"), TEXT("カードを描く距離 (背後)"), 200.f, 4000.f, 200.f, 1.f, 0, TEXT(" cm"),
					[](const FJIPOptions& O) { return O.CardRangeBack; }, [](FJIPOptions& O, float V) { O.CardRangeBack = V; }, false,
					TEXT("Same, for the area behind you (out of view). Turning around draws the cards back in."),
					TEXT("背後 (画面の外) の距離。振り向くとカードが描き直される。"));
				Back.MaxTextEn = TEXT("All"); Back.MaxTextJa = TEXT("すべて");
				L.Add(Back);
			}
			L.Add(MakeChoice(TabGraphics, TEXT("Anti-aliasing"), TEXT("アンチエイリアス"),
				{ { TEXT("FXAA"), TEXT("FXAA") }, { TEXT("Off"), TEXT("なし") }, { TEXT("TSR (may ghost)"), TEXT("TSR (残像が出ることあり)") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.AntiAliasing); }, [](FJIPOptions& O, float V) { O.AntiAliasing = static_cast<int32>(V); }));
			L.Add(MakeChoice(TabGraphics, TEXT("Global illumination"), TEXT("間接光"),
				{ { TEXT("Off"), TEXT("なし") }, { TEXT("Lumen"), TEXT("Lumen") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.GlobalIllumination); }, [](FJIPOptions& O, float V) { O.GlobalIllumination = static_cast<int32>(V); }, false,
				TEXT("Light bouncing off the cards and walls."), TEXT("カードや壁に反射して回り込む光。")));
			L.Add(MakeChoice(TabGraphics, TEXT("Reflections"), TEXT("反射"),
				{ { TEXT("Lumen"), TEXT("Lumen") }, { TEXT("Screen space"), TEXT("画面空間") }, { TEXT("Off"), TEXT("なし") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.Reflections); }, [](FJIPOptions& O, float V) { O.Reflections = static_cast<int32>(V); }));
			L.Add(MakeToggle(TabGraphics, TEXT("Volumetric fog"), TEXT("ボリュームフォグ"),
				[](const FJIPOptions& O) { return O.bVolumetricFog ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bVolumetricFog = V > 0.5f; }, false,
				TEXT("The haze in the room."), TEXT("部屋のもや。")));
			L.Add(MakeChoice(TabGraphics, TEXT("Texture filtering"), TEXT("テクスチャのフィルタ"),
				{ { TEXT("4x"), TEXT("4x") }, { TEXT("8x"), TEXT("8x") }, { TEXT("16x"), TEXT("16x") } },
				[](const FJIPOptions& O) { return static_cast<float>(O.Anisotropy); }, [](FJIPOptions& O, float V) { O.Anisotropy = static_cast<int32>(V); }));
			// ---------------- サウンド ----------------
			L.Add(MakeSlider(TabSound, TEXT("Master"), TEXT("全体の音量"), 0.f, 1.f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.MasterVolume; }, [](FJIPOptions& O, float V) { O.MasterVolume = V; }, false));
			L.Add(MakeSlider(TabSound, TEXT("Music"), TEXT("音楽"), 0.f, 1.f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.MusicVolume; }, [](FJIPOptions& O, float V) { O.MusicVolume = V; }, false));
			L.Add(MakeSlider(TabSound, TEXT("Sound effects"), TEXT("効果音"), 0.f, 1.f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.SfxVolume; }, [](FJIPOptions& O, float V) { O.SfxVolume = V; }, false));
			L.Add(MakeSlider(TabSound, TEXT("Ambient"), TEXT("環境音"), 0.f, 1.f, 0.05f, 100.f, 0, TEXT("%"),
				[](const FJIPOptions& O) { return O.AmbientVolume; }, [](FJIPOptions& O, float V) { O.AmbientVolume = V; }, false));

			// ---------------- 操作 ----------------
			L.Add(MakeSlider(TabControls, TEXT("Look sensitivity"), TEXT("視点の感度"), 0.2f, 3.f, 0.1f, 1.f, 1, TEXT("x"),
				[](const FJIPOptions& O) { return O.MouseSens; }, [](FJIPOptions& O, float V) { O.MouseSens = V; }, false));
			L.Add(MakeToggle(TabControls, TEXT("Invert horizontal look"), TEXT("視点の左右を反転"),
				[](const FJIPOptions& O) { return O.bInvertX ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bInvertX = V > 0.5f; }));
			L.Add(MakeToggle(TabControls, TEXT("Invert vertical look"), TEXT("視点の上下を反転"),
				[](const FJIPOptions& O) { return O.bInvertY ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bInvertY = V > 0.5f; }));
			L.Add(MakeToggle(TabControls, TEXT("Sprint: toggle"), TEXT("ダッシュ切り替え"),
				[](const FJIPOptions& O) { return O.bToggleSprint ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bToggleSprint = V > 0.5f; },
				false, TEXT("On: press once to start running, again to stop. Off: run while held."), TEXT("オン: 1回押すと走り続ける。オフ: 押している間だけ走る。")));
			L.Add(MakeToggle(TabControls, TEXT("Crouch: toggle"), TEXT("しゃがみ切り替え"),
				[](const FJIPOptions& O) { return O.bToggleCrouch ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bToggleCrouch = V > 0.5f; },
				false, TEXT("On: press once to crouch, again to stand. Off: crouch while held."), TEXT("オン: 1回押すとしゃがみ続ける。オフ: 押している間だけしゃがむ。")));

			// ---------------- キー ----------------
			{
				static TArray<FString> KeyNames;
				KeyNames.Reset();
				KeyNames.Reserve(JIPInput::NumActions * 2 + 2);
				for (int32 A = 0; A < JIPInput::NumActions; ++A)
				{
					KeyNames.Add(JIPInput::ActionName(static_cast<EJIPAction>(A), false));
					KeyNames.Add(JIPInput::ActionName(static_cast<EJIPAction>(A), true));
					FItem I;
					I.Tab = TabKeys;
					I.Kind = EKind::Key;
					I.Action = A;
					I.NameEn = *KeyNames[KeyNames.Num() - 2];
					I.NameJa = *KeyNames[KeyNames.Num() - 1];
					I.HintEn = TEXT("[Enter] or click, then press a key. [Esc] cancels. A key used elsewhere is swapped.");
					I.HintJa = TEXT("[Enter] かクリックして、キーを押す。[Esc] でやめる。使用中のキーは入れ替わる。");
					L.Add(I);
				}
			}

			// ---------------- HUD ----------------
			L.Add(MakeToggle(TabHud, TEXT("Hide HUD"), TEXT("HUD を隠す"),
				[](const FJIPOptions& O) { return O.bHideHud ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bHideHud = V > 0.5f; },
				false, TEXT("Hides every HUD element. It comes back when you restart the game."), TEXT("HUD を全部隠す。ゲームを再起動すると、また出てくる。")));
			L.Add(MakeSlider(TabHud, TEXT("HUD size"), TEXT("HUD の大きさ"), 0.7f, 1.5f, 0.05f, 1.f, 2, TEXT("x"),
				[](const FJIPOptions& O) { return O.HudScale; }, [](FJIPOptions& O, float V) { O.HudScale = V; }, false,
				TEXT("The size of the in-game HUD."), TEXT("ゲーム中の HUD 全体の大きさ。")));
			L.Add(MakeToggle(TabHud, TEXT("Hotbar and gauges"), TEXT("ホットバーとゲージ"),
				[](const FJIPOptions& O) { return O.bShowHotbar ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bShowHotbar = V > 0.5f; },
				false, TEXT("The keys still work when hidden."), TEXT("隠しても、キーはそのまま使える。")));
			L.Add(MakeToggle(TabHud, TEXT("Command list"), TEXT("操作ヒント (コマンド一覧)"),
				[](const FJIPOptions& O) { return O.bShowHelp ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bShowHelp = V > 0.5f; },
				false, TEXT("Show controls on the right side of the screen."), TEXT("画面右側に操作方法を表示する。")));

			// ---------------- ゲームプレイ ----------------
			L.Add(MakeToggle(TabGameplay, TEXT("Mission card"), TEXT("ミッションカード"),
				[](const FJIPOptions& O) { return O.bShowMissions ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bShowMissions = V > 0.5f; },
				false, TEXT("The card at the top left that tells you what to do next. Your progress is kept."), TEXT("左上に出て、次にやることを教えてくれるカード。隠しても、進み具合はそのまま。")));
			L.Add(MakeToggle(TabGameplay, TEXT("Hints"), TEXT("ヒント (1回きり)"),
				[](const FJIPOptions& O) { return O.bShowHints ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bShowHints = V > 0.5f; },
				false, TEXT("A short tip the first time you meet a new key or machine."), TEXT("新しいキーや機械に初めて出会ったとき、1回だけ出る短い説明。")));
			L.Add(MakeToggle(TabGameplay, TEXT("Tool sway"), TEXT("道具の揺れ"),
				[](const FJIPOptions& O) { return O.bScreenShake ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bScreenShake = V > 0.5f; },
				false, TEXT("Turn off to keep the tool in your hand and the title camera still."), TEXT("OFF にすると、手に持った道具とタイトル画面のカメラが動かなくなる。")));
			L.Add(MakeToggle(TabGameplay, TEXT("Reduce flashing"), TEXT("点滅をおさえる"),
				[](const FJIPOptions& O) { return O.bReduceFlashing ? 1.f : 0.f; }, [](FJIPOptions& O, float V) { O.bReduceFlashing = V > 0.5f; },
				false, TEXT("Keep the bat's eyes, HUD, light pillars and generator lights steady. Machine beacons still rotate."), TEXT("コウモリの目、HUD、光の柱、発電機の点滅をおさえる。装置の回転灯はそのまま。")));
			return L;
		}
	}

	const TArray<FItem>& Items()
	{
		static const TArray<FItem> Cache = Build();
		return Cache;
	}

	FString TabName(int32 Tab, bool bJapanese)
	{
		switch (Tab)
		{
		case TabSound: return bJapanese ? TEXT("サウンド") : TEXT("Sound");
		case TabControls: return bJapanese ? TEXT("操作") : TEXT("Controls");
		case TabKeys: return bJapanese ? TEXT("キー") : TEXT("Keys");
		case TabHud: return TEXT("HUD");
		case TabDisplay: return bJapanese ? TEXT("画面") : TEXT("Display");
		case TabColor: return bJapanese ? TEXT("色合い") : TEXT("Color");
		case TabGameplay: return bJapanese ? TEXT("ゲームプレイ") : TEXT("Gameplay");
		default: return bJapanese ? TEXT("描画") : TEXT("Graphics");
		}
	}

	FString ValueText(const FItem& Item, const FJIPOptions& O, bool bJapanese)
	{
		if (Item.Kind == EKind::Key) { return JIPInput::KeyText(JIPInput::GetKey(O, static_cast<EJIPAction>(Item.Action))); }
		if (!Item.Get) { UE_LOG(LogTemp, Error, TEXT("JIPOptions: item %s has no getter (tab %d kind %d)"), Item.NameEn, Item.Tab, static_cast<int32>(Item.Kind)); return FString(TEXT("?")); }
		const float V = Item.Get(O);
		switch (Item.Kind)
		{
		case EKind::Toggle: return V > 0.5f ? (bJapanese ? TEXT("オン") : TEXT("On")) : (bJapanese ? TEXT("オフ") : TEXT("Off"));
		case EKind::Choice:
		{
			const int32 Idx = FMath::Clamp(FMath::RoundToInt(V), 0, Item.Choices.Num() - 1);
			return Item.Choices.IsValidIndex(Idx) ? FString(bJapanese ? Item.Choices[Idx].Value : Item.Choices[Idx].Key) : FString();
		}
		default:
		{
			if (V >= Item.Max - 0.001f && Item.MaxTextEn) { return bJapanese ? Item.MaxTextJa : Item.MaxTextEn; }
			const double Shown = static_cast<double>(V) * static_cast<double>(Item.DispScale);
			FString Num = Item.Decimals <= 0 ? FString::Printf(TEXT("%.0f"), Shown) : (Item.Decimals == 1 ? FString::Printf(TEXT("%.1f"), Shown) : FString::Printf(TEXT("%.2f"), Shown));
			return Num + Item.Unit;
		}
		}
	}

	float GetNormalized(const FItem& Item, const FJIPOptions& O)
	{
		if (Item.Kind == EKind::Key) { return 0.f; }
		return Item.Max > Item.Min ? FMath::Clamp((Item.Get(O) - Item.Min) / (Item.Max - Item.Min), 0.f, 1.f) : 0.f;
	}

	void Step(const FItem& Item, FJIPOptions& O, int32 Delta)
	{
		if (Item.Kind == EKind::Key) { return; }
		float V = Item.Get(O);
		if (Item.Kind == EKind::Slider)
		{
			V = FMath::Clamp(V + Item.Step * static_cast<float>(Delta), Item.Min, Item.Max);
			// 刻みに丸める (浮動小数の誤差が溜まらないように)
			V = Item.Min + FMath::RoundToFloat((V - Item.Min) / Item.Step) * Item.Step;
		}
		else
		{
			const int32 N = FMath::RoundToInt(Item.Max) + 1;
			V = static_cast<float>(((FMath::RoundToInt(V) + Delta) % N + N) % N);
		}
		Item.Set(O, V);
	}

	void SetSliderNormalized(const FItem& Item, FJIPOptions& O, float T01)
	{
		if (Item.Kind != EKind::Slider) { return; }
		float V = Item.Min + FMath::Clamp(T01, 0.f, 1.f) * (Item.Max - Item.Min);
		V = Item.Min + FMath::RoundToFloat((V - Item.Min) / Item.Step) * Item.Step;
		Item.Set(O, FMath::Clamp(V, Item.Min, Item.Max));
	}

	void ApplyPreset(FJIPOptions& O, int32 Preset)
	{
		Preset = FMath::Clamp(Preset, 0, 3);
		O.QualityPreset = Preset;
		struct FPreset { int32 Shadow; float Range; int32 Layers; int32 GI; int32 Refl; bool bFog; int32 Aniso; float Front; float Back; float MaxCards; };
		static const FPreset P[4] = {
			{ 1, 200.f, 2, 0, 1, false, 0, 800.f, 400.f, 40000.f },     // Low (既定。最軽量)
			{ 2, 300.f, 3, 1, 0, true, 2, 1400.f, 600.f, 70000.f },     // Medium
			{ 3, 400.f, 4, 1, 0, true, 2, 2400.f, 1000.f, 120000.f },    // High
			{ 3, 500.f, 6, 1, 0, true, 2, 4000.f, 4000.f, 200000.f },    // Ultra (カードを範囲で限らず全部描く)
		};
		O.ShadowQuality = P[Preset].Shadow;
		O.CardShadowRange = P[Preset].Range;
		O.CardLayers = P[Preset].Layers;
		O.GlobalIllumination = P[Preset].GI;
		O.Reflections = P[Preset].Refl;
		O.bVolumetricFog = P[Preset].bFog;
		O.Anisotropy = P[Preset].Aniso;
		O.CardRangeFront = P[Preset].Front;
		O.CardRangeBack = P[Preset].Back;
		O.MaxCards = P[Preset].MaxCards;
	}

	void ResetTab(FJIPOptions& O, int32 Tab)
	{
		const FJIPOptions D;
		switch (Tab)
		{
		case TabDisplay:
			O.WindowMode = D.WindowMode; O.ResolutionIndex = D.ResolutionIndex; O.ResolutionScale = D.ResolutionScale;
			O.bVSync = D.bVSync; O.FpsLimitIndex = D.FpsLimitIndex;
			break;
		case TabColor:
			O.Brightness = D.Brightness; O.Warmth = D.Warmth; O.Saturation = D.Saturation; O.Contrast = D.Contrast;
			O.Vignette = D.Vignette; O.Bloom = D.Bloom; O.FilmGrain = D.FilmGrain;
			break;
		case TabSound:
			O.MasterVolume = D.MasterVolume; O.MusicVolume = D.MusicVolume; O.SfxVolume = D.SfxVolume; O.AmbientVolume = D.AmbientVolume;
			break;
		case TabControls:
			O.MouseSens = D.MouseSens; O.bInvertX = D.bInvertX; O.bInvertY = D.bInvertY; O.bToggleSprint = D.bToggleSprint; O.bToggleCrouch = D.bToggleCrouch;
			break;
		case TabKeys:
			O.Keys.Reset();
			break;
		case TabHud:
			O.bHideHud = D.bHideHud; O.HudScale = D.HudScale; O.bShowHotbar = D.bShowHotbar; O.bShowHelp = D.bShowHelp;
			break;
		case TabGameplay:
			O.bShowMissions = D.bShowMissions; O.bShowHints = D.bShowHints;
			O.bScreenShake = D.bScreenShake; O.bReduceFlashing = D.bReduceFlashing;
			break;
		default:
			ApplyPreset(O, D.QualityPreset);
			O.AntiAliasing = D.AntiAliasing;
			break;
		}
	}
}
