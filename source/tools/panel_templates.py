"""Expand reviewed label families against extracted UI literals at build time.

No runtime replacement of words in scene/asset names is performed.
"""
import re


def panel_terms(sources: dict, manual: dict) -> dict:
    pairs = dict(manual)
    def add(source, target):
        pairs.setdefault(source, target)
    for i in range(10): add(f'Show Activity {i}', f'显示活动 {i}')
    for i in range(2, 5): add(f'{i} Handles', f'{i} 个控制柄')
    for i in (2, 3):
        for a, b, left, right in [('Bottom','Top','下','上'),('Top','Bottom','上','下'),
                                 ('Left','Right','左','右'),('Right','Left','右','左')]:
            add(f'{i} {a}, 1 {b}', f'{left} {i} 个，{right} 1 个')
    for action, verb in {'Clear':'清除','Memorize':'记忆','Restore':'恢复','Zero':'归零',
                         'Copy':'复制','Lock':'锁定','Unlock':'解锁'}.items():
        for subject, noun in {'Figure':'人物','Selected Item(s)':'所选项目','Selected Node(s)':'所选节点'}.items():
            for ending, tail in {'':'',' Pose':'姿态',' Shape':'形状',' Rigging':'绑定',
                                 ' By Path':'（按路径）',' By Type':'（按类型）'}.items():
                add(action + ' ' + subject + ending, verb + noun + tail)
    for noun, zh in {'Figure':'人物','Selected Item(s)':'所选项目'}.items():
        for attr, tail in {'Pose':'姿态','Shape':'形状'}.items():
            add('Paste ' + noun + ' ' + attr, '粘贴' + zh + tail)
            add('Paste ' + attr + ' to ' + noun, '将' + tail + '粘贴到' + zh)
    for action, verb in {'Increase':'提高','Decrease':'降低','Reset':'重置'}.items():
        for speed, zh in {'Leveling':'水平校正','Move':'移动','Rotation':'旋转'}.items():
            add(f'{action} {speed} Speed', verb + zh + '速度')
    for panel, zh in {'Cameras':'相机','Lights':'灯光','Draw Settings':'显示设置','Render Settings':'渲染设置',
                      'Shaping':'塑形','Surfaces':'表面','Posing':'姿态','Parameters':'参数',
                      'Simulation Settings':'模拟设置','Smart Content':'智能内容','Scene':'场景','Install':'安装'}.items():
        for page, tail in {'Advanced':'高级','Editor':'编辑器','Presets':'预设','Hardware':'硬件',
                          'Bridge':'桥接','Canvases':'画布','Files':'文件','Products':'产品','Outline':'大纲'}.items():
            add(panel + ' - ' + page, zh + ' - ' + tail)
    for name, zh in {'Created Date':'创建日期','Install Date':'安装日期','Last Update':'最后更新日期',
                     'Order Date':'订购日期','Release Date':'发布日期'}.items():
        for order, tail in {'Oldest First':'最早优先','Recent First':'最近优先'}.items():
            add(f'Sort by {name} : {order}', f'按{zh}排序：{tail}')
    for name, zh in {'Group ID':'组 ID','Product ID':'产品 ID'}.items():
        for order, tail in {'Highest First':'降序','Lowest First':'升序'}.items():
            add(f'Sort by {name} : {order}', f'按{zh}排序：{tail}')
    add('Sort by Name : A to Z','按名称排序：A 到 Z')
    add('Sort by Name : Z to A','按名称排序：Z 到 A')
    for action, zh in {'Align':'对齐','Distribute':'分布'}.items():
        for subject, target in {'Backs (-Z)':'后侧（-Z）','Bottoms (-Y)':'底部（-Y）',
            'Centers':'中心','Fronts (+Z)':'前侧（+Z）','Lefts (-X)':'左侧（-X）',
            'Origins':'原点','Rights (+X)':'右侧（+X）','Tops (+Y)':'顶部（+Y）'}.items():
            add(f'{action} : {subject}', f'{zh}：{target}')
    for axis in 'XYZ':
        for label, zh in {'Axis Symmetry':'轴对称','Bulge Left Map':'左侧膨胀贴图',
                          'Bulge Right Map':'右侧膨胀贴图','Rotation':'旋转',
                          'Rotation Map':'旋转贴图','Position':'位置'}.items():
            add(axis + ' ' + label, axis + ' ' + zh)
    fields = {'X':'X','Y':'Y','Z':'Z','W':'W','Component':'分量','Weight':'权重','Layer Color':'图层颜色',
              'Mode':'模式','Emission':'自发光','Intensity':'强度','Cutout Opacity':'裁切不透明度',
              'Displacement':'置换','Normal':'法线','Backface':'背面','Geometry':'几何体','Hair':'头发',
              'IOR':'折射率','Surface':'表面','Thin Walled':'薄壁','Volume':'体积',
              'Scattering':'散射','Absorption Coefficient':'吸收系数','Emission Intensity':'自发光强度',
              'Scattering Coefficient':'散射系数','Value':'值','Val':'值','Roughness U':'U 粗糙度',
              'Roughness V':'V 粗糙度','Tangent U':'U 切线','Tangent V':'V 切线',
              'Position':'位置','Source Flags':'源标志','Mono':'单色值','Tint':'色调'}
    bases = {'BSDF Component':'BSDF 分量','Color BSDF Component':'彩色 BSDF 分量',
             'EDF Component':'EDF 分量','Color EDF Component':'彩色 EDF 分量',
             'VDF Component':'VDF 分量','Color VDF Component':'彩色 VDF 分量',
             'BSDF Measurement':'BSDF 测量值','Anisotropy Return':'各向异性结果','Color Layer':'颜色层',
             'Material Emission':'材质自发光','Material Geometry':'材质几何体',
             'Material':'材质','Material Surface':'材质表面','Material Volume':'材质体积',
             'Noise Deriv2':'噪声二阶导数','Noise Return':'噪声结果','Volume Coefficients':'体积系数',
             'Texture Coordinate Info':'纹理坐标信息','Texture Return':'纹理结果'}
    for source in sources:
        match = re.fullmatch(r'(Bool|Int|Float|Double)([234](?:x[234])?)?(?: Get ([XYZW])| \[I\])?', source)
        if match:
            dtype = (match[1] or '') + (match[2] or '')
            # Retain shader data-type identifiers, rather than invent new types.
            add(source, dtype + (' 获取 ' + match[3] if match[3] else ' [I]' if source.endswith('[I]') else ''))
    for base, zh in bases.items():
        add(base, zh)
        add(base + ' Isvalid', zh + '是否有效')
        for field, target in fields.items(): add(base + ' Get ' + field, zh + '：获取' + target)
    for kind in ['BSDF','EDF','VDF']:
        for mode, zh in {'Clamped':'限制范围','Normalized':'归一化','Unbounded':'无界'}.items():
            add(f'{mode} Mix {kind} Component', f'{zh}混合 {kind} 分量')
            add(f'Color {mode} Mix Color {kind} Component', f'彩色{zh}混合彩色 {kind} 分量')
    # Finite label families; the final result only includes observed sources.
    for name, zh in {'Images':'图像', 'Modified':'已修改项',
                     'Non-Simulation Settings':'非模拟设置', 'Non-Transforms':'非变换属性',
                     'Rotations':'旋转', 'Scales':'缩放', 'Simulation Settings':'模拟设置',
                     'Transforms':'变换', 'Translations':'平移', 'Values':'数值'}.items():
        add('Check All ' + name, '勾选全部' + zh)
        add('Check All ' + name + ' Only', '仅勾选全部' + zh)
        add('Uncheck All ' + name, '取消勾选全部' + zh)
    for axis in 'XYZ':
        for action, zh in {'Rotate':'旋转', 'Scale':'缩放', 'Translate':'平移'}.items():
            add(f'Constrain {axis} {action}', f'约束 {axis} 轴{zh}')
            add(f'Constraint {axis} {action} Offset', f'约束 {axis} 轴{zh}偏移')
        for label, zh in {'Bulge Left':'左侧膨胀', 'Bulge Right':'右侧膨胀',
                          'Center':'中心', 'End':'端点', 'Headlamp Offset':'头灯偏移',
                          'Neg':'负向', 'Pos':'正向', 'Orientation':'朝向', 'Origin':'原点',
                          'Rotate Delta':'旋转增量', 'Scale Scalar':'缩放系数',
                          'Trans':'平移', 'Translate Delta':'平移增量'}.items():
            add(axis + ' ' + label, axis + ' ' + zh)
        add('Rotate on ' + axis, '绕 ' + axis + ' 轴旋转')
        add('Translate on ' + axis, '沿 ' + axis + ' 轴平移')
        add('Scale in ' + axis, '沿 ' + axis + ' 轴缩放')
    for axes in ['X and Y', 'Y and Z', 'Z and X']:
        add('Translate in ' + axes, '沿 ' + axes.replace(' and ', '、') + ' 轴平移')
        add('Scale in ' + axes, '沿 ' + axes.replace(' and ', '、') + ' 轴缩放')
    for view, zh in {'Back':'后', 'Bottom':'底', 'Front':'前', 'Left':'左',
                     'Perspective':'透视', 'Right':'右', 'Top':'顶'}.items():
        add(f'Activate the {view} view camera', '切换到' + zh + '视图相机')
    for dialog, zh in {'About Installed Plugins':'关于已安装插件',
        'About Your Video Card':'显卡信息', 'Bake To Transforms':'烘焙到变换',
        'Character Loading Options':'角色加载选项', 'Content Directory Manager':'内容目录管理器',
        'Fit To':'适配目标', 'Preferences':'首选项', 'Preset Exceeds Limits':'预设超出限制',
        'Render Directory Manager':'渲染目录管理器', 'Render Settings':'渲染设置',
        'Symmetry':'对称'}.items():
        add(f'Show the {dialog} dialog', '显示“' + zh + '”对话框')
        add(f'Show the {dialog} Dialog', '显示“' + zh + '”对话框')
    for source, zh in list(pairs.items()):
        for suffix in ['', ':', ' :', '...', '…']:
            key = source + suffix
            if key in sources: add(key, zh + ('：' if ':' in suffix else '…' if suffix else ''))
        if 'Video: ' + source in sources: add('Video: ' + source, '视频：' + zh)
    normalized = {}
    for source, target in pairs.items():
        key = re.sub(r'\.{3}$|…$|\s*:$', '', source.replace('&', '').strip()).strip()
        # Prefer the base label to an added colon/ellipsis variant. Otherwise
        # '&File' could accidentally acquire the 'File...' translation.
        # A colon-only help heading ("Frame:" = camera framing) must not
        # override a standalone label ("Frame" = animation frame).
        normalized.setdefault((key, source.rstrip().endswith(':')), target)
    result = {}
    for source in sources:
        key = re.sub(r'\.{3}$|…$|\s*:$', '', source.replace('&', '').strip()).strip()
        target = pairs.get(source, normalized.get((key, source.rstrip().endswith(':'))))
        if target:
            result[source] = target
    return result
